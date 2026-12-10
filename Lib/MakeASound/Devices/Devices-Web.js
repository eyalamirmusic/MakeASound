// The JS half of AudioSession-Web.cpp and NativeFormat-Web.cpp.

addToLibrary({
  // A browser opens an AudioContext suspended until the page has had a gesture,
  // and miniaudio resumes its streams on the first click or touch only, once.
  // This resumes every started stream still suspended on any press or key, for
  // as long as the page lives, so a key on the typing keyboard starts the sound
  // as a click does, and a stream opened later is covered too.
  makeasound_resume_on_gesture: () => {
    if (typeof document == 'undefined' || globalThis.makeAsoundResumesOnGesture)
      return;

    globalThis.makeAsoundResumesOnGesture = true;

    const resume = () => {
      const miniaudio = globalThis.miniaudio;

      if (!miniaudio)
        return;

      for (const device of miniaudio.devices) {
        if (device && device.webaudio
            && device.state === miniaudio.device_state.started
            && device.webaudio.state === 'suspended')
          device.webaudio.resume();
      }
    };

    for (const type of ['pointerdown', 'pointerup', 'keydown', 'touchend', 'click'])
      document.addEventListener(type, resume, true);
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
