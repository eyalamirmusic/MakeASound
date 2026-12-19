# Speech

Speech to text: the words someone says into the microphone, or into audio the
app hands over, as partial transcripts while they speak and a final one when
they stop. The umbrella is `<MakeASound/Speech/MakeASoundSpeech.h>`, the target
`MakeASound::Speech`.

On iOS and macOS the recognizer is Apple's Speech framework
(`SFSpeechRecognizer`, `Speech-Apple.mm`). Everywhere else the same calls exist:
every query answers `Unsupported` or empty, and every session ends with
`ErrorCode::Unsupported` through the same callbacks (`Speech-Default.cpp`).

## Recognizer

One recognition session at a time, from `start()` to `onEnded`. Use it from the
main thread; `appendAudio` alone may come from any thread. Every callback runs on
the main thread, on a later turn of the event loop, never from inside the call
that caused it.

- `start()` returns false, with nothing called, while a session is running.
  Otherwise zero or more `onTranscript` calls follow, the last one `isFinal`
  where the platform reached a final transcript, then at most one `onError`,
  then exactly one `onEnded`.
- `stop()` ends the audio; the final transcript and `onEnded` follow.
- `cancel()` ends it at once: nothing more is called for that session, not even
  `onEnded`. Destroying the `Recognizer` cancels.
- `start()` does not ask for authorization. A session started without it ends
  with `ErrorCode::NotAuthorized`.

A `Transcript`'s `text` is everything heard so far in the session, not only the
latest words. `confidence` is 0 to 1 where the platform reports it; on Apple,
on final transcripts only.

`Speech.cpp` keeps these rules for every backend. A backend's `Detail::Session`
reports from any thread through `Detail::SessionEvents`; the `Recognizer` moves
each report to the main thread and drops the ones from a session that is no
longer current. Tests script sessions through the `Recognizer(SessionFactory)`
constructor.

## Options

- `locale`: a BCP 47 tag such as `"en-US"` (`"en_US"` works too). Empty is the
  user's current locale.
- `requireOnDevice`: never use a server. Without an on-device model for the
  locale the session ends with `OnDeviceUnavailable`.
- `reportPartialResults`: transcripts while the user speaks, not only the last.
- `addPunctuation`: where the platform can (iOS 16, macOS 13).

## Errors

- `Unsupported`: no recognizer on this platform.
- `MissingUsageDescription`: the Info.plist lacks a usage description the input
  needs (below). No request is made.
- `NotAuthorized`: the status is not `Authorized`; call `requestAuthorization`.
- `LocaleUnsupported`: no recognizer for the locale.
- `OnDeviceUnavailable`: `requireOnDevice`, and the locale has no on-device
  model.
- `RecognizerUnavailable`: the recognizer cannot run now, often because a
  server-backed locale has no network.
- `AudioSession`: the session could not be made to record, or its category
  cannot record under `LeaveAlone`.
- `AudioInput`: no input device, or its stream would not open.
- `NoSpeech`: nobody said anything the recognizer could recognize.
- `RecognitionFailed`: anything else the recognizer reported.

## Authorization and Info.plist

On Apple the app needs `NSSpeechRecognitionUsageDescription` in its Info.plist,
plus `NSMicrophoneUsageDescription` for `AudioInput::Microphone`; add them with
`eacp_add_plist_entries`. Without them `isSupported` is false, the status is
`Unsupported`, and a session ends with `MissingUsageDescription`.

`getAuthorizationStatus` combines speech recognition's status with the
microphone's (for `Microphone`) and answers the more restrictive one.
`requestAuthorization` asks for what is still undecided, speech recognition
first, then the microphone, and answers once on the main thread. It asks
nothing where the status is already decided, unsupported or the app is
headless. A `Denied` user turns it back on in Settings, Privacy & Security;
`Restricted` is a device policy the user cannot change.

`isAvailable` and `getSupportedLocales` ask nobody for anything and need no
authorization.

## Audio input

`AudioInput::Microphone`: the recognizer opens the default input device on a
`DeviceManager` of its own (`Detail::MicrophoneInput`), its blocks crossing an
`AudioFeed`.

`AudioInput::AppProvided`: the app hands blocks over with
`Recognizer::appendAudio` or an `AudioFeed`, from whatever it already records
with. No stream is opened, the microphone is not asked for, and the audio
session is left alone. `appendAudio` takes interleaved float samples, copies
them before it returns, takes a lock and allocates, so an audio callback pushes
to an `AudioFeed` instead.

### The audio session

`AudioSessionPolicy` says what `Microphone` does to iOS's audio session, which
the whole app shares. Elsewhere there is no session (`hasAudioSession()` is
false) and both policies behave alike.

- `ConfigureIfNeeded`: a session already in the Record or PlayAndRecord
  category is left as it is. Otherwise the stream opens with
  `makeRecordingSessionConfig(getSessionState())`: PlayAndRecord with the
  session's own options, mode, rate and block size, plus `defaultToSpeaker`.
  When the session ends, a session another stream still holds gets its
  category, options and mode back; one nothing holds is deactivated. A category
  change is a route change the app's own streams see, so an app that records
  anyway opens its own stream in PlayAndRecord and uses `AppProvided`.
- `LeaveAlone`: the session is never changed. If its category cannot record,
  the session ends with `ErrorCode::AudioSession`.

On iOS the route has no input until the session can capture, so
`MicrophoneInput` applies the recording config before it reads the default
input.

## AudioFeed

`AudioFeed` takes audio from an audio callback to a `Recognizer` (or any
`Sink`) without the callback locking or allocating. `push()` averages every
channel to mono into a lock-free queue of 128 blocks of 256 frames, about 0.7
seconds at 48 kHz. A message-thread timer calls `flush()` every 20 ms, handing
what arrived to the sink in order, consecutive blocks at one rate as one call.
What the queue has no room for is dropped and counted in
`getDroppedFrames()`.

Construct and destroy it on the message thread; one thread pushes. Call
`flush()` yourself to hand audio over sooner or before destroying the feed.
