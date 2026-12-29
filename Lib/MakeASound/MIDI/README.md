# MIDI

## SysEx and `Buffer`

A `SysEx` of up to `SysEx::inlineBytes` (32) lives in the event itself, which covers the short control messages: GM/GS/XG reset, MTC, master volume, an identity reply. A longer one keeps only the address of its bytes, so `Event` stays small. Read the bytes through `bytes()`, `begin()` and `end()`, never through `data`, which for a long message holds the address.

The device queues carry only inline SysEx. A longer dump from a port needs callback mode, which has no cap.

`Event::sysExReferring` makes an event of any length. Past the inline size the event points at the caller's bytes, which must outlive it until a `Buffer` copies them. This is how a format adapter hands a host's dump to `PluginWrapper::pushMidiIn` without a copy of its own.

A `Buffer` is a block's events plus a byte arena for long SysEx:

- `reserveSysEx()` sizes the arena (zero until then). It never grows on its own: when it cannot hold a message, `add()` and `addSysEx()` drop it, return false and count it in `sysExDropped()`, rather than allocate. `clear()` empties events, arena and count.
- The event storage grows as a `Vector`'s does, so audio-thread callers reserve it and check `capacity()` before `add()`.
- Only `add()`, `push_back()`, `addSysEx()` and `addFrom()` copy a long message's bytes into the arena. The inherited `Vector` members that insert (`insert`, `create`, `assign`, ...) copy the event as it is, so a long SysEx added through them still refers to its old bytes.
- Copying a buffer copies its arena and points the copies' events at it. Moving one keeps the arena's storage, so its events stay valid.
- `sortByOffset()` is stable: a note-off still precedes a note-on at the same offset.

## Standard MIDI Files

`MIDI::File` reads and writes SMF types 0, 1 and 2. Events stay raw bytes, in file order, with absolute times in ticks: nothing is sorted, paired or dropped on the way in or out. Ordering simultaneous events, note-on/off pairing and whole-file conversion to seconds are left to the caller. Everything allocates; each event owns its bytes, and reading has no cap on the event count.

A `TimedMessage`'s `bytes` is the whole event in its stored form:

| Kind | Bytes |
| --- | --- |
| Channel message | `8n`..`En` and its data bytes, always with the status byte |
| Meta event | `FF type VLQ(length) data...`, exactly as in the file |
| SysEx | `F0` then the bytes after the file's length field (normally ending in `F7`); `F7` escapes likewise |
| System message | `F1`..`F6`, `F8`..`FE` and their data bytes |

The meta helpers: tempo is `FF 51 03 tt tt tt`, time signature `FF 58 04 nn dd cc bb` (the denominator is 2^dd), end of track `FF 2F 00`. `timeFormat` is the header's division as a signed 16-bit value; an SMPTE one is `(-framesPerSecond << 8) | ticksPerFrame`, so 25 fps at 40 ticks is -6360 (`E7 28`).

`readFrom` fails, leaving the `File` untouched, when the header is unusable, including a division of 0 or SMPTE with 0 ticks per frame. Otherwise it reads every track chunk the header counts, each as far as its bytes go. A chunk length is clamped to the bytes remaining, and bytes after the last counted track are ignored.

`writeTo` appends a header, then one chunk per track with running status, events in the order given. Type 0 merges all tracks into one, stably by time. Times are rounded to ticks (NaN and negatives to 0, at most 2^53) and each delta is clamped to `0FFFFFFF`. A meta event whose length field disagrees with its bytes is re-encoded; a channel or system message is written at its status's length, extra bytes dropped; an empty event, one too short for its status or one not starting with a status byte is skipped. Only an end-of-track with no data ends a track. It fails, appending nothing, for a type other than 0, 1 or 2, a time format of 0 or outside 16 bits, or too many tracks.

`TempoMap::ticksToSeconds` assumes 120 bpm before the first tempo. SMPTE formats ignore tempo and divide by frames per second times ticks per frame; frame code 29 is 30 drop-frame (30000/1001 fps). The `seconds` that `File::tempoMap()` fills in equal `ticksToSeconds(message.time)` bit for bit: both share one fused multiply-add walk.

## Conversions

`convertMidi` and `toBytes` convert between wire bytes and `Event`, whose values are normalised floats: 0..1, and -1..+1 for pitch bend. `toBytes` quantises to 7 or 14 bits and clamps.
