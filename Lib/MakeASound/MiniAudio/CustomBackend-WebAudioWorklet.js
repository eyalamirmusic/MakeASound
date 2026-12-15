// The JS half of CustomBackend-WebAudioWorklet.cpp, on the page's thread.

addToLibrary({
  // A shared-memory build runs only on a cross-origin isolated page, so what is
  // left to ask is whether the browser has AudioWorklets at all. Node has no
  // AudioContext, so the device library there falls back to miniaudio's null
  // backend.
  makeasound_worklet_is_supported: () =>
    typeof AudioContext != 'undefined' && typeof AudioWorkletNode != 'undefined'
        ? 1 : 0,

  makeasound_worklet_can_capture: () =>
    typeof navigator != 'undefined' && navigator.mediaDevices
        && navigator.mediaDevices.getUserMedia ? 1 : 0,

  // The node plays into the destination; a capture stream's microphone plays
  // into the node once the browser grants it. The browser's voice processing is
  // off, so the input is the microphone's own, as on the other platforms.
  makeasound_worklet_connect__deps: ['$emscriptenGetAudioObject'],
  makeasound_worklet_connect: (context, node, capture) => {
    const audioContext = emscriptenGetAudioObject(context);
    const worklet = emscriptenGetAudioObject(node);

    worklet.connect(audioContext.destination);

    if (!capture)
      return;

    const constraints = {
      echoCancellation: false,
      noiseSuppression: false,
      autoGainControl: false,
    };

    navigator.mediaDevices.getUserMedia({audio: constraints, video: false})
      .then((microphone) => {
        if (audioContext.makeAsoundClosed) {
          microphone.getTracks().forEach((track) => track.stop());
          return;
        }

        audioContext.makeAsoundMicrophone = microphone;
        audioContext.createMediaStreamSource(microphone).connect(worklet);
      })
      .catch((error) => console.error('MakeASound: no microphone: ' + error));
  },

  // A started context is listed in makeAsoundStartedContexts, which
  // Devices-Web.js resumes on the page's next gesture.
  makeasound_worklet_set_running__deps: ['$emscriptenGetAudioObject'],
  makeasound_worklet_set_running: (context, running) => {
    const audioContext = emscriptenGetAudioObject(context);
    const started = globalThis.makeAsoundStartedContexts ??= new Set();

    if (running) {
      started.add(audioContext);
      audioContext.resume().catch(() => {});
    } else {
      started.delete(audioContext);
      audioContext.suspend().catch(() => {});
    }
  },

  // The microphone stops, both handles go (node may be 0, if the worklet never
  // started) and the context closes, after which no block can run: the stream
  // is freed only then. Closed rather than emscripten_destroy_audio_context's
  // suspend, which would leave the AudioWorklet's thread behind.
  makeasound_worklet_close__deps: ['$emAudio', '$callUserCallback',
                                   'makeasound_worklet_closed'],
  makeasound_worklet_close: (context, node, stream) => {
    const audioContext = emAudio[context];

    if (node) {
      emAudio[node].disconnect();
      delete emAudio[node];
    }

    delete emAudio[context];
    audioContext.makeAsoundClosed = true;
    globalThis.makeAsoundStartedContexts?.delete(audioContext);

    if (audioContext.makeAsoundMicrophone)
      audioContext.makeAsoundMicrophone.getTracks().forEach((track) => track.stop());

    audioContext.close()
      .catch(() => {})
      .finally(() => callUserCallback(() => _makeasound_worklet_closed(stream)));
  },

  makeasound_worklet_report__deps: ['$UTF8ToString'],
  makeasound_worklet_report: (message) =>
    console.error('MakeASound: ' + UTF8ToString(message)),
});
