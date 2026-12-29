// node Serve.mjs <dir> <page> <chrome> [timeout seconds]
//
// Serves <dir> cross-origin isolated (COOP/COEP, which a shared-memory program
// needs), opens <page> in headless Chrome with its audio muted and played into
// a fake output (a real device may never start rendering headless, and nothing
// can reach the speakers), the gesture rule off and a fake microphone granted,
// and exits with what the page posts to /done: 0 if it passed.

import {spawn} from 'node:child_process';
import {mkdtempSync, readFileSync, rmSync} from 'node:fs';
import http from 'node:http';
import {tmpdir} from 'node:os';
import path from 'node:path';

const [dir, page, chrome, timeoutSeconds = '60'] = process.argv.slice(2);

const types = {
  '.html': 'text/html',
  '.js': 'text/javascript',
  '.mjs': 'text/javascript',
  '.wasm': 'application/wasm',
};

const isolated = {
  'Cross-Origin-Opener-Policy': 'same-origin',
  'Cross-Origin-Embedder-Policy': 'require-corp',
  'Cache-Control': 'no-store',
};

let browser;
let profile;

const finish = (code, text) => {
  console.log(text);

  if (browser)
    browser.kill();

  // Chrome holds its profile until it has gone.
  setTimeout(() => {
    try {
      rmSync(profile, {recursive: true, force: true});
    } catch {
    }

    process.exit(code);
  }, 500);
};

const server = http.createServer((request, response) => {
  if (request.method === 'POST' && request.url === '/done') {
    let body = '';
    request.on('data', (chunk) => body += chunk);
    request.on('end', () => {
      response.writeHead(204, isolated);
      response.end();

      const result = JSON.parse(body);
      finish(result.passed ? 0 : 1, result.text);
    });
    return;
  }

  const file = path.join(dir, decodeURIComponent(new URL(request.url, 'http://x').pathname));

  try {
    const data = readFileSync(file);
    response.writeHead(200, {...isolated,
      'Content-Type': types[path.extname(file)] ?? 'application/octet-stream'});
    response.end(data);
  } catch {
    response.writeHead(404, isolated);
    response.end();
  }
});

server.listen(0, '127.0.0.1', () => {
  const url = `http://127.0.0.1:${server.address().port}/${page}`;
  profile = mkdtempSync(path.join(tmpdir(), 'worklet-smoke-'));

  browser = spawn(chrome, [
    '--headless=new',
    '--mute-audio',
    '--disable-audio-output',
    '--autoplay-policy=no-user-gesture-required',
    '--use-fake-device-for-media-stream',
    '--use-fake-ui-for-media-stream',
    '--no-first-run',
    '--no-default-browser-check',
    `--user-data-dir=${profile}`,
    '--enable-logging=stderr',
    url,
  ], {stdio: ['ignore', 'ignore', 'pipe']});

  // The page's console, for a page that never gets as far as reporting.
  browser.stderr.on('data', (chunk) => {
    for (const line of chunk.toString().split('\n'))
      if (line.includes('CONSOLE'))
        console.log(line);
  });

  browser.on('exit', (code) => {
    if (code !== null && code !== 0)
      finish(1, `Chrome exited with ${code} before the page reported`);
  });
});

setTimeout(() => finish(1, 'timed out: the page never reported'),
           Number(timeoutSeconds) * 1000);
