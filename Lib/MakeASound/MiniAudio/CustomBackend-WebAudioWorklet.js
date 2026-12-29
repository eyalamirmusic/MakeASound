// The JS half of CustomBackend-WebAudioWorklet.cpp, on the page's thread.

addToLibrary({
  makeasound_worklet_is_supported: () =>
    typeof AudioContext != 'undefined' && typeof AudioWorkletNode != 'undefined'
        && globalThis.crossOriginIsolated === true ? 1 : 0,

  makeasound_worklet_can_capture: () =>
    typeof navigator != 'undefined' && navigator.mediaDevices
        && navigator.mediaDevices.getUserMedia ? 1 : 0,

  // Test hook (Tests/WebAudioWorklet): makeAsoundRefuseWorklet fails every worklet.
  makeasound_worklet_refused: () => globalThis.makeAsoundRefuseWorklet ? 1 : 0,

  $makeAsoundConnectMicrophone: (audioContext, node) => {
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
        audioContext.createMediaStreamSource(microphone).connect(node);
      })
      .catch((error) => console.error('MakeASound: no microphone: ' + error));
  },

  makeasound_worklet_connect__deps: ['$emAudio', '$makeAsoundConnectMicrophone'],
  makeasound_worklet_connect: (context, node, capture) => {
    const audioContext = emAudio[context];
    const worklet = emAudio[node];

    worklet.connect(audioContext.destination);

    if (capture)
      makeAsoundConnectMicrophone(audioContext, worklet);
  },

  // Planar buffers, channel after channel, one quantum at a time.
  makeasound_worklet_fall_back__deps: ['$emAudio', '$makeAsoundConnectMicrophone',
                                       'makeasound_worklet_render_fallback'],
  makeasound_worklet_fall_back: (context, stream, input, inputChannels, output,
                                 outputChannels, quantum, capture) => {
    const audioContext = emAudio[context];
    const processor = audioContext.createScriptProcessor(
        4096, Math.max(inputChannels, 1), outputChannels);

    processor.onaudioprocess = (event) => {
      const frames = event.outputBuffer.length;

      for (let start = 0; start < frames; start += quantum) {
        for (let ch = 0; ch < inputChannels; ++ch) {
          const from = event.inputBuffer.getChannelData(
              Math.min(ch, event.inputBuffer.numberOfChannels - 1));
          HEAPF32.set(from.subarray(start, start + quantum),
                      (input >> 2) + ch * quantum);
        }

        _makeasound_worklet_render_fallback(stream);

        for (let ch = 0; ch < outputChannels; ++ch) {
          const offset = (output >> 2) + ch * quantum;
          event.outputBuffer.getChannelData(ch).set(
              HEAPF32.subarray(offset, offset + quantum), start);
        }
      }
    };

    audioContext.makeAsoundFallback = processor;
    processor.connect(audioContext.destination);

    if (capture)
      makeAsoundConnectMicrophone(audioContext, processor);
  },

  // Devices-Web.js resumes makeAsoundStartedContexts on the page's next gesture.
  makeasound_worklet_set_running__deps: ['$emAudio'],
  makeasound_worklet_set_running: (context, running) => {
    const audioContext = emAudio[context];
    const started = globalThis.makeAsoundStartedContexts ??= new Set();

    if (running) {
      started.add(audioContext);
      audioContext.resume().catch(() => {});
    } else {
      started.delete(audioContext);
      audioContext.suspend().catch(() => {});
    }
  },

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

    if (audioContext.makeAsoundFallback) {
      audioContext.makeAsoundFallback.onaudioprocess = null;
      audioContext.makeAsoundFallback.disconnect();
    }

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
