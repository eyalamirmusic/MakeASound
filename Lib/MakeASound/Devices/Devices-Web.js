// The JS half of AudioSession-Web.cpp and NativeFormat-Web.cpp.

addToLibrary({
  // A browser opens an AudioContext suspended until the page has had a gesture,
  // and miniaudio resumes its streams on the first click or touch only, once.
  // This resumes every started stream not running on any press or key, for as
  // long as the page lives, so a key on the typing keyboard starts the sound as
  // a click does, and a stream opened later is covered too. Safari leaves a
  // context 'interrupted' (not 'suspended') after a call, the lock screen or
  // another tab's audio, and a phone browser may stop one while the page is
  // hidden, so it is tried again when the page shows. Which events count as a
  // gesture differs: a touch's pointerdown does not on a phone, its pointerup
  // and touchend do; a resume the browser refuses is let go quietly. Passive
  // and in the capture phase, so nothing the page does with the event gets in
  // the way.
  makeasound_resume_on_gesture: () => {
    if (typeof document == 'undefined' || globalThis.makeAsoundResumesOnGesture)
      return;

    globalThis.makeAsoundResumesOnGesture = true;

    // miniaudio's ScriptProcessor devices, or the AudioWorklet backend's
    // started contexts (CustomBackend-WebAudioWorklet.js).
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

  // The Audio Session API (Safari 17 and later), set before the stream's
  // AudioContext is made. Elsewhere there is none to set.
  makeasound_set_web_audio_session_type__deps: ['$UTF8ToString'],
  makeasound_set_web_audio_session_type: (type) => {
    if (typeof navigator == 'undefined' || !navigator.audioSession)
      return;

    try {
      navigator.audioSession.type = UTF8ToString(type);
    } catch (error) {
    }
  },

  // What miniaudio's own device query does, once per process rather than once
  // per device per enumeration: a settings panel enumerates twice a second, and
  // every AudioContext the query made was a new one. 0 where there is none.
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
