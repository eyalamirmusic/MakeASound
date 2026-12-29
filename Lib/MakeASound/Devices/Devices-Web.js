// The JS half of AudioSession-Web.cpp and NativeFormat-Web.cpp.

addToLibrary({
  // Resumes every started stream on any gesture, and when the page shows again.
  // See Devices/README.md.
  makeasound_resume_on_gesture: () => {
    if (typeof document == 'undefined' || globalThis.makeAsoundResumesOnGesture)
      return;

    globalThis.makeAsoundResumesOnGesture = true;

    // miniaudio's devices and the AudioWorklet backend's started contexts.
    const resume = () => {
      const wake = (context) => {
        if (context.state !== 'running' && context.state !== 'closed')
          context.resume().catch(() => {});
      };

      for (const context of globalThis.makeAsoundStartedContexts ?? [])
        wake(context);

      const miniaudio = globalThis.miniaudio;

      if (!miniaudio)
        return;

      for (const device of miniaudio.devices) {
        if (device && device.webaudio
            && device.state === miniaudio.device_state.started)
          wake(device.webaudio);
      }
    };

    const options = {capture: true, passive: true};

    for (const type of ['pointerdown', 'pointerup', 'keydown', 'touchend', 'click'])
      document.addEventListener(type, resume, options);

    document.addEventListener('visibilitychange', () => {
      if (document.visibilityState === 'visible')
        resume();
    });

    if (typeof window != 'undefined')
      window.addEventListener('pageshow', resume);
  },

  // Safari 17+ only; set before the stream's AudioContext is made.
  makeasound_set_web_audio_session_type__deps: ['$UTF8ToString'],
  makeasound_set_web_audio_session_type: (type) => {
    if (typeof navigator == 'undefined' || !navigator.audioSession)
      return;

    try {
      navigator.audioSession.type = UTF8ToString(type);
    } catch (error) {
    }
  },

  // Asked once per process; 0 where there is no AudioContext.
  makeasound_web_sample_rate: () => {
    try {
      const Context = globalThis.AudioContext || globalThis.webkitAudioContext;
      const temporary = new Context();
      const rate = temporary.sampleRate;
      temporary.close();
      return rate;
    } catch (error) {
      return 0;
    }
  },
});
