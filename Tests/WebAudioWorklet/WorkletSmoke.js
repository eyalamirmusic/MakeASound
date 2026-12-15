// The JS half of WorkletSmoke.cpp: the result goes to Serve.mjs, which exits
// with it.

addToLibrary({
  worklet_smoke_report__deps: ['$UTF8ToString'],
  worklet_smoke_report: (passed, message) => {
    const text = UTF8ToString(message);
    console.log(text);
    fetch('/done', {method: 'POST', body: JSON.stringify({passed: !!passed, text})});
  },
});
