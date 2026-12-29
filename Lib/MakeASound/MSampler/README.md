# MSampler

Sample playback for games: decoded samples, loaders, a voice and a `Mixer`. Where it sits among the libraries, and its build options, is in `Docs/Architecture.md`. The rules that keep its audio path from allocating or freeing are in `Docs/Invariants.md` under "MSampler".

## Quick start

```cpp
auto player = MSampler::Player();
player.start();
player.getMixer().play(jumpSound);
```

`Player` (target `MakeASound::MSamplerPlayer`, outside the `MSampler.h` umbrella) needs the device library. Without it, put a `Mixer` in your own `Engine` or call `Mixer::render` from your own callback.

## Samples and their lifetime

`makeSample()` is the only way to make a `Sample`, and it goes through `makeMessageThreadPtr()`. The reaper behind it keeps one reference to every tracked object, so the audio thread can copy and drop a `SamplePtr` freely: a copy is an atomic increment, a drop an atomic decrement, and never the last one. The reaper releases an object in a pass on the message thread once its `use_count()` reaches 1.

- `makeMessageThreadPtr()` and `makeSample()` lock and allocate: never call them on the audio thread.
- The guarantee holds only for pointers made there. A `shared_ptr` made another way, or a `weak_ptr::lock()` on the audio thread, can still be the last reference wherever it is dropped.
- An object that held the last reference to another tracked one frees it on the next pass. `reapMessageThreadPtrsNow()` runs one pass at once and returns how many it destroyed; loop until it returns 0 to drain a chain (tests, shutdown).
- Passes run every 250 ms while anything is tracked and stop when nothing is.

A `Sample` is immutable. Its constructor copies a referring `Buffer`, so it never points at memory someone else frees.

## Loading

`loadWav`, `loadAiff`, `loadOggVorbis` and `loadFlac` each take a `ByteSource`, a `Span` or a pointer and size (the shape an embedded resource comes in). They decode the whole file at its own rate and return null when the bytes do not decode or hold no frames. WAV covers what `Files::WavReader` reads (PCM 8 to 32 bits, float 32 and 64, RIFF or RF64); AIFF covers AIFF and AIFF-C. `loadOggVorbis` always returns null unless `canLoadOggVorbis()`, and `loadFlac` unless `canLoadFlac()`. `loadAudioFile` picks Ogg Vorbis when the bytes start with `OggS` and FLAC when they start with `fLaC`, whatever the file's name, and otherwise tries WAV, then AIFF.

## SampleVoice

One playing sample: a fractional read position in the sample's own frames, stepped by the ratio of the sample's rate to the device's, read with linear interpolation. A looping voice interpolates across its seam into frame 0; a one-shot holds its last frame. Each voice has a fixed gain and a linear fade, used to stop, pause and resume without a click. Stopping a paused voice clears it at once.

Channel mapping into the output: a one-channel output gets the average of the sample's channels. Otherwise a mono sample goes to channels 0 and 1, and a sample with more channels maps channel c onto output channel c for as many channels as both have. Other output channels are left alone.

`addTo` mixes into the output and returns false once the voice has finished: a one-shot reached its end, or a stop's fade ran out. A paused voice adds nothing and stays active.

## Mixer

One music voice (looping by default, pausable) and a pool of one-shot sound voices, each group with its own volume, under a master volume. Every volume change glides over `volumeRampSeconds`, and every stop, steal, pause and resume fades over `fadeSeconds`.

- **Threads.** One control thread (the game's) calls the public non-audio members. The command queue is single-producer, so it must be exactly one thread. Each call queues a command, does not allocate, and returns false when the queue is full. The audio thread calls `process()` or `render()`, which apply the queued commands at the start of the block. `prepare()`, `reset()` and the destructor follow `Processor`'s rules: never while `process()` can run.
- **Stealing.** With every sound voice busy, `VoiceStealing::Oldest` (the default) fades out the voice that started longest ago and plays the new sound in its place; `None` drops the new sound.
- **Sample lifetime.** A command carries its `SamplePtr`, and the voice keeps it while it plays. The caller may drop its own `SamplePtr` as soon as `play()` returns.
- **render.** Overwrites the output with the mix. A block longer than the prepared maximum is rendered in pieces, and output channels past the prepared count are silent. Before `prepare()` the output is cleared and the commands wait. With no output channel, the voices still advance, so one-shots still end.
- **reset** snaps the volumes to their targets and leaves the voices playing, so music carries on across a device restart.
- `isMusicPlaying()` is true from `playMusic()` until a stop or, for a one-shot, its end as the last rendered block saw it. It stays true while paused, as SDL_mixer's `Mix_PlayingMusic` does. `getNumActiveSounds()` counts busy sound voices as of the last block, not fading ones.
- Volumes are linear gains; negative values are taken as 0. The getters return the target the audio thread glides towards.

## Player

A `Mixer` on the default output device. It owns a `DeviceManager`, an `Engine` with no MIDI (so no MIDI client is created) and the `Mixer`. The `Engine` prepares the `Mixer` before the stream opens, prepares it again for the rate and block size the device settled on, and stops the stream before the `Mixer` is destroyed.

- `start()` opens the default output at its own rate (`NO_DEVICES_FOUND` when there is none). `start(rate)` asks for a rate the device may not honour. `start(config)` drops the capture side, opens an unset block size at `Engine::defaultBlockSize`, restarts a running stream, and on failure leaves no stream running and the `Player` usable.
- A device that comes back at another rate or block size (the OS changed it, or auto-recovery re-opened it) plays silence and asks for a restart. `poll()` grants it: it stops the stream, re-prepares the `Mixer` and opens it again, and returns true whether or not the device came up. Music and voices carry on across it. A message-thread timer calls `poll()` every `pollIntervalMs`; an app with no eacp event loop calls it from its own frame loop.
- Every member is for the message thread, which is also the `Mixer`'s control thread. `DeviceManager`'s notifications are left to the app through `getDevices()`.
