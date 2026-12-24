# Devices

`DeviceManager`, `Engine`, the audio session and the platform device queries. The stream itself runs on a `StreamBackend`: miniaudio (`../MiniAudio/README.md`) for everything, plus a voice-processing backend on Apple. A backend that only runs streams for a special case implements `StreamBackend` alone; miniaudio also owns enumeration and the notification queue. The rules that must not break are in `Docs/Invariants.md`, under "Device library".

## Endpoints

`getDevices()` merges an input and an output of one name into one `DeviceInfo`, whose `id` lasts as long as the manager. `getEndpoints()` lists each direction of each device on its own, under the backend's own id, so two devices of one name stay apart. An `EndpointId` can be stored and compared across runs; treat its `value` as opaque.

- `StreamParameters::forEndpoint(id, channels)` opens that endpoint only: while it is absent the open fails with `NO_DEVICES_FOUND`, and `autoRecover` waits for it rather than moving to another device.
- `StreamParameters::forSystemDefault(channels)` leaves the choice to the system. The stream follows a change of default on Core Audio and shared-mode WASAPI, and wherever the sound server moves streams itself (PulseAudio, PipeWire).
- `getEndpointFormat(id)` and `getDefaultEndpointFormat(input)` ask for what the device runs. They probe it, so they are separate from the listing.
- Neither selection combines with voice processing, which reports `NOT_SUPPORTED`.

How far an id lasts depends on the backend. Core Audio (the device UID), WASAPI (the endpoint id), DirectSound (its GUID) and PulseAudio (the sink or source name) keep it across restarts. ALSA's names carry card numbers, which can change when cards do, and WinMM's are positions in its list. AAudio, JACK and the web only name a default, so their ids are not valid. On iOS and the web the format has no sample format, and on iOS no endpoint is flagged as the default: the list is the current route.

## Notifications

`DeviceNotification` reports what the device did on its own. A Stopped or interrupted stream reports itself not running. With `setAutoRecover` on, a Stopped stream is re-opened, and so is one whose interruption ends with `InterruptionEndedShouldResume`. Prefer `drainNotifications()` from a UI timer or idle callback: the notification callback runs on an OS thread, on macOS inside a Core Audio property listener, and sometimes while recovery holds the device.

`StreamConfig::lossPolicy = DeviceLossPolicy::StopAndReport` is for a host that moves its streams itself. Whatever `setAutoRecover` says, the stream is never re-opened and never moved: when its device goes, or the OS stops it for good (some rate changes do), the host hears `DeviceLost` once in place of `Stopped`, `isRunning()` turns false, `getLastError()` answers `DEVICE_DISCONNECT`, and the device is closed in the background. Start again from the host's own thread, not from the notification. A device that only falls silent counts as lost after a second or two. Two more things differ from the default:

- A device that is not there fails the open with `NO_DEVICES_FOUND`. By default a `DeviceInfo` that no longer matches opens the system default.
- `forSystemDefault` opens the endpoint that is the default at that moment and stays on it. Where the backend names no endpoint (AAudio, JACK, the web, iOS), the platform still routes the stream.

It does not combine with voice processing, which reports `NOT_SUPPORTED`.

## Watching for devices

`DeviceWatcher` calls back with the endpoints added and removed and the defaults changed, each direction on its own. It holds a list, starting from the one `getEndpoints()` gives before `start()`, and every batch is the exact difference from that list to a fresh one: apply the batches in order and the list stays right. Events are collected until 100 ms pass without one, or for at most a second, so a device that goes and returns within that time is not reported, though a stream on it is still lost.

macOS (Core Audio property listeners) and Windows (`IMMNotificationClient`) have events. Elsewhere `start()` answers `NOT_SUPPORTED` and nothing polls; a host that wants changes there calls `refresh()` when it suits it. The web has no watcher thread, so there the list stays empty.

The callback runs on the watcher's own thread with no lock held, and may call any `DeviceManager` method, `stop()` and `start()` included. `stop()` and the destructor return once a callback in flight has finished, so don't call them while holding a lock the callback takes; from inside the callback they return at once.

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
