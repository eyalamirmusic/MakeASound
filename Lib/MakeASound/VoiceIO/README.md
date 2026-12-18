# VoiceIO

The Apple voice-processing backend behind `VoiceProcessingBackend`. Other
platforms build `NullVoiceIO-Factory.cpp`, which returns no backend.

## The stream

One `kAudioUnitSubType_VoiceProcessingIO` unit, with its input element (1) and
output element (0) both enabled. The input callback renders the processed
microphone into a mono FIFO. The render callback reads it and calls the host's
callback in blocks of at most the config's `maxBlockSize`, with the output the
host fills. A microphone that runs ahead of the output is trimmed back to one
slice.

On macOS, a side the config leaves on the system default follows the default;
a side naming a device is pinned to it. On iOS the unit follows the audio
session's route.

## Recovery

As in the miniaudio backend, a worker thread re-opens the stream when:

- the unit stops on its own,
- a device it was on goes away,
- a new default appears on macOS,
- an interruption ends and the system asks for playback to resume,
- the media services reset.

A watchdog catches a unit that goes quiet without reporting it. An
interruption that ends without asking to resume leaves the restart to the
host.
