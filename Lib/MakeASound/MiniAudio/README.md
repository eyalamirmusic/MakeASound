# MiniAudio

The stream backend behind `DeviceManager` on every platform. It also owns device enumeration and the notification queue. The rules that must not break are in `Docs/Invariants.md`, under "Device library".

## Backends

With no backend named, the context uses miniaudio's own order, with a custom backend (the web's AudioWorklet) ahead of it. A list of exactly one backend fails rather than falling through to the next. A backend that won't initialise leaves the manager alive but empty. `getAvailableBackends()` initialises each compiled-in backend once, since each probe is a real connection attempt (a PulseAudio socket, a JACK handshake); `ma_backend_null` is never offered.

## Devices

- An id is a slot in a registry keyed by device name, so it survives re-enumeration and hotplug. Ids are per backend: `setBackend` clears the registry and the cache.
- Where the platform describes the route itself (`getNativeFormat`: iOS and the web), that answer wins. On iOS miniaudio's per-device query costs a RemoteIO instance, whose RPC to the audio daemon aborts the process when it times out; on the web it made a new AudioContext per call.
- `currentSampleRate` comes from the platform, because miniaudio lists only the supported rates.
- Defaults are resolved in order of authority: the platform's own default (`getDefaultDeviceName`), then the backend's flags, then the first candidate. Core Audio marks every capture device in a duplex unit as default, and playback is enumerated first, so without the platform's answer a merged duplex entry would outrank the capture device the user chose.
- Devices are opened at their full native channel count, so miniaudio does no channel conversion; the callback picks the selected slice and clears the rest of the output.

## Block size

`maxBlockSize` is the requested period, not the backend's. With fixed-size callbacks miniaudio buffers the backend's periods up to the requested size; reporting the internal period would have every block arrive longer than the size the stream claimed. An AudioWorklet is the exception (`customBackendCallsBackPerPeriod`): its 128-frame quanta are each due within one quantum.

## Session

Every open applies the session config before `ma_device_init`, not once: an interruption or a reroute can hand the session back deactivated, and recovery re-opens through the same path. Unset fields follow the stream, so asking the manager for 44100 asks the route for it too.

## Recovery

- `shouldRun` is what the host asked for; `streamRunning` is whether a stream is actually up. A machine with no device has the first set and the second clear, and recovery keeps trying. A config that names no device is not retried.
- A Stopped notification hands the re-open to the recovery worker. The worker also wakes on a timer, because a driver can stop calling back while the OS still reports it running: the watchdog treats a stream with no callback for longer than the starvation timeout as dead. It waits for the first callback after an open before judging.
- Our own teardown makes the OS report a stop; `stopping` is raised across it so that report is dropped.
- An interruption holds recovery and the watchdog off until it ends. A voice-processing stream reports its own interruptions.
- Dropouts are measured from the clock, since miniaudio's callback carries no status: a block that arrives a whole period (plus a margin for jitter) after the last one missed its deadline. Playback reports an underflow, capture-only an overflow.
- The re-open re-points the config at the fresh cache entry, since a device that comes back may have other channel counts or rates. A device that is gone for good leaves no cache entry, and miniaudio opens the system default.

## Web AudioWorklet

`CustomBackend-WebAudioWorklet.cpp` and its `.js` half. An AudioWorklet needs a THREADS build and a cross-origin isolated page; without them the context fails and miniaudio's ScriptProcessor backend takes the stream. `onDeviceInit` returns at once and the worklet thread and node arrive asynchronously; a stream started earlier plays once the node is connected. A worklet that cannot be made falls back to a ScriptProcessor on the same context, which calls `process()` on the page's thread a quantum at a time. A capture-only node is still connected to the destination, since a node that reaches no destination is not processed. Only playback streams ask for a sample rate: Firefox captures badly at any rate but the device's.
