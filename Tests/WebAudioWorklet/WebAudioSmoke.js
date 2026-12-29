// The JS half of WebAudioSmoke.cpp: the result goes to Serve.mjs, which exits
// with it.

addToLibrary({
  web_audio_smoke_report__deps: ['$UTF8ToString'],
  web_audio_smoke_report: (passed, message) => {
    const text = UTF8ToString(message);
    console.log(text);
    fetch('/done', {method: 'POST', body: JSON.stringify({passed: !!passed, text})});
  },

  web_audio_smoke_refuses_worklets: () => globalThis.makeAsoundRefuseWorklet ? 1 : 0,
});
