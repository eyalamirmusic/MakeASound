# Devices

`DeviceManager`, `Engine`, the audio session and the platform device queries. The stream itself runs on a `StreamBackend`: miniaudio (`../MiniAudio/README.md`) for everything, plus a voice-processing backend on Apple. A backend that only runs streams for a special case implements `StreamBackend` alone; one that also enumerates devices implements `DeviceBackend`, as miniaudio does, and is listed in `makeDeviceBackends()`. `DeviceManager` keeps every listed one alive and uses one at a time: `setBackend` picks it in `pickDeviceBackend` and stops the one it leaves. A stopped backend must hold no device. The notification queue is `DeviceManager`'s own (`DeviceNotifications`), so it outlives a switch. The rules that must not break are in `Docs/Invariants.md`, under "Device library".

## Settings a UI shows

`getAvailableBackends()` lists the usual systems first, then ASIO where it is built in and a driver is installed. `getBlockSizes()` asks the current backend; an ASIO driver answers only once it has opened, and its answer can change with the rate, so a UI asks again after each open.

`openControlPanel()` shows the running driver's own settings window (`hasControlPanel()`, ASIO only) and returns at once: the call goes to the driver thread from a thread of the backend's. ASIO has no way to ask whether a driver has a window, so the first call on a driver without one still returns `NoError`; from the driver's answer until the next `start()`, `hasControlPanel()` is false and the call returns `NOT_SUPPORTED`. It is also false while recovery re-opens the stream.

A driver that shows its window modally holds the driver thread until the user closes it. `stop()`, `start()`, `setConfig()`, `setBackend()`, recovery and the manager's destructor wait for that; audio, `getDevices()` and `getBlockSizes()` do not.

## Notifications

`DeviceNotification` reports what the device did on its own. A Stopped or interrupted stream reports itself not running. With `setAutoRecover` on, a Stopped stream is re-opened, and so is one whose interruption ends with `InterruptionEndedShouldResume`. Prefer `drainNotifications()` from a UI timer or idle callback: the notification callback runs on an OS thread, on macOS inside a Core Audio property listener, and sometimes while recovery holds the device.

## Voice processing

`VoiceProcessingOptions` asks the platform for echo cancellation, noise suppression and gain control. Only Apple has it (a VoiceProcessingIO unit on macOS and iOS). Elsewhere the open fails with `NOT_SUPPORTED` instead of opening a stream without it, since a caller that asked for echo cancellation and did not get it feeds its output back into its input. A voice-processing stream is always duplex with one processed input channel, at the config's rate. It needs an input side; the output side is optional and renders silence when absent. Block sizes vary from callback to callback, never past `maxBlockSize`.

On iOS the route has no input until the session can capture, so a default duplex config read before any capturing stream comes back without one. The voice stream takes the missing input from the session once it is active.

## Engine

`Engine` runs a `Processor` on a `DeviceManager` stream, with a `MidiManager`'s open inputs feeding its main MIDI bus (queue mode only: an input opened with a callback is delivered there). The main input bus reads the capture channels and the main output bus writes the playback channels. A bus channel the device has no side for reads silence or writes into a bin; a bus wider than the device repeats its first input channel, so a mono microphone reaches both sides of a stereo bus; a device channel past the bus is cleared. Nothing is copied: the buffers refer into the callback's.

MIDI output buses are cleared every block. Sending is not audio-thread safe, so a processor that sends hands its events to a thread of its own (the standalone format's `MidiSender`).

A stream that turns up in a shape the spec does not fit (another rate, or a block or device maximum past the spec's) plays silence and asks for a restart. The host grants it from its own thread with `takeRestartRequest()` and `restart()` on a timer it already keeps; `StandaloneHost::poll()` does this for the standalone format. A host that never asks keeps a silent stream, never a crashed one. `restart()` prepares for the largest block seen, so a device that reports less than it delivers does not ask again forever.

## Audio session

Only iOS has a session. On the web, `applySessionConfig` sets `navigator.audioSession.type` where Safari 17+ offers it (`"playback"` keeps Playback audible with the ring switch on silent), and makes the page's gestures resume streams. A browser opens an AudioContext suspended until a gesture, and miniaudio resumes only on the first click; `Devices-Web.js` resumes every started stream on any press or key, for the page's lifetime, and again when the page shows (Safari leaves a context `interrupted` after a call or the lock screen). On a phone a touch's `pointerdown` is not a gesture; `pointerup` and `touchend` are.

`makeRecordingSessionConfig` serves a stream that records beside the app's own (Speech's microphone): the current session where its category can already record, otherwise PlayAndRecord with its options plus `defaultToSpeaker`, and its mode unless PlayAndRecord refuses it (SpokenAudio falls back to Default). The rate and block size stay as preferences, so the route does not move under a running stream.

On Android a host's own open may show the microphone prompt; recovery's retries never do, or the prompt would return every interval after a refusal. Asking on every host open is safe: eacp folds a request made while the prompt is up into the one showing, and after "don't ask again" Android refuses silently. The retry after a grant opens the stream.

The iOS interruption observer uses no queue, so nothing waits on a main run loop a command-line host does not have.

## Sample rates

`pickCompatibleSampleRate` prefers a rate the device is already clocked at over the one it would prefer: moving a shared device re-clocks it under every other app, and where the platform resamples instead the stream pays for a hidden converter.
