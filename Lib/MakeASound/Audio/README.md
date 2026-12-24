# Audio

The format-neutral processing vocabulary: `Processor`, the `ProcessSpec` it is
prepared for and the `ProcessContext` it is handed each block. An app runs a
`Processor` through `Engine` with a device behind it; a plugin is one with a host
behind it.

## Buffer

`SampleBuffer<T>` holds planar `float` or `double` samples. `Buffer` is
`SampleBuffer<float>`, the type every callback and context uses;
`SampleBuffer<double>` is the 64-bit buffer, with the same interface. `Buffer`
is an alias, so forward-declare it by including `BufferFwd.h`.

A `Buffer` is planar samples that it either owns or refers to: a host's
channel array, another `Buffer`, a backend's scratch. Every access goes through
a table of per-channel pointers plus a start offset, so a sub-range or a channel
subset is another `Buffer` over the same table, with no storage of its own and
no channel cap.

It is move-only. Copying is spelled out: `copyOf()` for a deep copy,
`getSubBuffer(0)` for an alias. A const `Buffer` hands out `ConstChannel`s and
cannot be sliced, since the slice would be writable. `ReadOnlyBuffer` wraps a
read-only table (a host's inputs) and hands its `Buffer` out only as const.

`getChannelPointers()` returns the table with the start offset beside it rather
than applied, so a buffer over sample 0 of its table (every owning buffer, and
anything a host handed over) can pass it straight to a C API. Owning buffers
start each channel on a 64-byte boundary relative to the allocation.

A `ChannelIterator` holds the shape by value, so
`for (auto channel: info.getOutput())` is safe after the temporary is gone.

## ProcessSpec and ProcessContext

`ProcessSpec::sampleRate` is the host's rate as given: every plugin format
passes a double (VST3, AU, AUv3; AAX a float), and video pull-up and pull-down
rates such as 44055.94 are not whole. Device I/O stays integral, since hardware
clocks are (`DeviceInfo`, `StreamConfig`, `AudioCallbackInfo`); `Engine`
converts at its boundary. `roundSampleRate()` is for code that needs an integer:
a table sized per second, a rate used as a key or printed.

A context's audio buffers refer to memory the host owns. The `main*()`
accessors return bus 0, or a stand-in for a bus the layout did not declare: an
empty `Buffer` for audio, a `MIDI::Buffer` that reads empty and swallows writes
for MIDI. Code written against `mainOutput()` runs unchanged under a layout
with no output, and an undeclared bus is an empty block rather than an
out-of-bounds read. Each declared MIDI bus gets a SysEx arena as large as a
device port assembles; the stand-ins get none.

`Processor::reset()` follows a gap in the stream: a restart, an xrun, a device
change.

## Offline rendering

`isOffline` means the host renders faster or slower than real time (a bounce,
an export): the plugin may trade speed for quality and must not count on the
wall clock. A hosted plugin is told at prepare: a VST3 through
`ProcessSetup::processMode` (and every block's `ProcessData`) as `kOffline`, an
Audio Unit through `kAudioUnitProperty_OfflineRender` before it is initialized,
a CLAP plugin through `clap.render` before it is activated. A host that
switches prepares again.

Our own plugins see it in `ProcessSpec` and per block in `ProcessContext`. The
VST3 adapter reads each block's `ProcessData::processMode`, the AU
`kAudioUnitProperty_OfflineRender`, the AUv3 `renderingOffline`, and AAX its
Entering/ExitingOfflineMode notifications. A host that switches while they are
prepared has their adapter prepare them again with the new value. A device
stream and the standalone are always real time.

## Playhead

`isValid` is false where there is no host at all (a device stream, a standalone
app). The `has*` flags say which musical fields the host supplied. They are true
by default, so a host that fills a `Playhead` by hand supplies what it set; a
format adapter starts from `nothingSupplied()` and marks each field its host
gave. A field not supplied keeps its default (120 BPM, 4/4; position, bar start
and loop 0), so code that never reads a flag never divides by a zero tempo or
meets a 0/0 meter. An adapter treats a host's tempo or time signature of 0 as
not supplied.

A hosted plugin is told what is marked (VST3's `ProcessContext` validity flags,
CLAP's transport flags) and the defaults for the rest; an Audio Unit, whose
callbacks have no flags, is answered with the defaults. `withSafeDefaults()`
also unmarks a tempo that is not positive and finite and a time signature with
a part below 1.

`barIndexFor()` counts a position a rounding error short of a bar line as in the
new bar.

## Parameter changes

A `ParameterChange` is one host automation point, by the parameter's index in
the plugin's list. It is a step when `rampSamples` is 0; otherwise sample
`sampleOffset + k` (0 <= k <= `rampSamples`) holds
`previousValue + (value - previousValue) * k / rampSamples`, so a ramp may end
past the block. Values are normalized. A plugin that reads only its parameters'
values already sees each at the block's end.

`ParameterChanges` is sorted by offset, each change carrying both its ends.
`sortByOffset()` is stable, as `MIDI::Buffer::sortByOffset()` is.

`spanOf()` gives the first and last samples of the block that a change sets:
its offset clamped into the block, and the end of its ramp (its offset, for a
step) held short of the next change of its parameter and of the block's end. A
ramp that ended before the block lands its end value at its first sample.
`last` < `first` when a later change at the same sample supersedes it.

Two allocation-free walks split the list for code that cannot follow a ramp
sample by sample. Both clamp offsets into the block.

- `forEachSegment()` is for a plugin's own process. It yields consecutive
  sub-blocks covering the block, a new one at each change's offset and, while a
  ramp runs, at most `rampStep` samples long. A plugin that reads
  `valueAt(index, start, current)` once per sub-block is never more than
  `rampStep` samples behind a ramp and never misses a step.
- `forEachStep()` is for a host feeding a plugin whose format has no ramps
  (CLAP). It calls `visit(position, offset, value, isLast)` once for a step, and
  for a ramp at its first sample, every `rampStep` samples along it and at its
  last, with `isLast` true on a change's final call. The calls are in time order
  within a change, not across changes: a host sorts what it collects. A ramp
  that starts past the block holds its start value until then.
