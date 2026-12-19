# Files

`MakeASoundFiles`: WAV and AIFF reading and writing over byte sources and sinks,
built on the core alone. The umbrella is `<MakeASound/Files/MakeASoundFiles.h>`.

## Bytes

A reader decodes from a `ByteSource`, random-access bytes: a file
(`FileSource`), a block of memory (`MemorySource`, owning a vector or viewing
bytes someone else keeps alive, such as a memory-mapped file), or a consumer's
own stream. `ByteSource::read` copies at most `INT_MAX` bytes per call.

A writer puts its bytes into a `ByteSink`: a sequential write position that can
be moved back to anywhere already written, so a header written first can be
patched once the sizes are known. `MemorySink` grows a vector; `getData()` is as
long as the furthest position reached. `FileSink` creates or truncates a file
and buffers its writes, so an error such as a full disk may only show when it
flushes: call `close()` and check it before trusting the file.

Both file streams use 64-bit offsets on every platform.

## Samples

Every reader and writer converts between float and integer samples by one pair
of rules (`SampleConversion.h`). An integer sample of any depth is handled
left-justified in an `int32`, so a 16-bit sample `s` is `s * 65536`.

- `floatToInt32`: `x <= -1` gives `INT32_MIN`, `x >= 1` gives `INT32_MAX`, a NaN
  gives 0, and anything else the nearest integer (ties to even) to
  `2147483647 * x`, computed in double. The float and double overloads agree.
- `int32ToFloat`: `sample / 2^31`, rounded once to the nearest float. Exact for
  every 8-, 16- and 24-bit sample.

Writers store float input in an integer file through `floatToInt32` and an
arithmetic shift to the depth; a float32 file stores the floats unchanged and a
float64 one widens them. `int32` input is shifted, or for float32 goes through
`int32ToFloat` (for float64, divided by `2^31` exactly).

`BitDepth::pcm8` is unsigned (offset binary) in WAV and signed in AIFF.

## Readers

`WavReader`, `AiffReader` and `OggVorbisReader` share one shape: `open()` parses
the file and returns false (leaving every accessor at its default, 0) for one it
cannot decode; opening again forgets the previous file. `read()` fills
`dest[0]` to `dest[numChannels() - 1]`; frames before 0 or past the end read as
0, a null channel pointer is skipped, and it returns false, with `dest`
untouched, when closed, for `numFramesToRead < 0` or a null `dest`. A file cut
short, or a source that shrinks after `open()`, reads as far as its bytes go.
One thread reads at a time.

- `WavReader`: RIFF and RF64; PCM 8, 16, 24 and 32 bits and IEEE float 32 and 64,
  in the plain or the `WAVE_FORMAT_EXTENSIBLE` format chunk (including Ambisonic
  B-format); chunks in any order. Metadata chunks come back as a `Metadata`.
  Samples are measured against the whole source, so a file whose RIFF size is
  wrong still reads. What a file can make `open()` hold is bounded: 16 MB per
  metadata chunk (a larger one is skipped), 4096 metadata chunks, 4096 entries
  per `LIST`.
- `AiffReader`: AIFF and AIFF-C; big-endian PCM 8 to 32 bits (`NONE`, `twos`),
  little-endian PCM (`sowt`), big-endian float (`fl32`/`FL32`, `fl64`/`FL64`).
  The 80-bit rate is returned exactly. No metadata.
- `OggVorbisReader`: one logical stream, any channel count, decoded through
  stb_vorbis. Built only with `MAKEASOUND_BUILD_OGG_VORBIS`, so it is not in the
  umbrella: include `OggVorbisReader.h` directly. `open()` copies the whole file
  (up to `INT_MAX` bytes), so the source need not outlive the reader. Reading on
  from where the last `read()` stopped decodes straight on; anywhere else seeks.
  Frames a damaged stream does not decode read as 0.

## Writers

`WavWriter` and `AiffWriter` write the header at `open()` (a valid file with no
frames, starting at the sink's position), the samples as they come, and patch
the final sizes in at `finish()`, which pads the data to an even length, leaves
the sink at the end of the file and closes the writer. `open()` returns false,
with nothing written, for invalid options or a sink that refuses the bytes. A
writer that is destroyed open finishes, but its result is lost: call `finish()`.
`finish()` returning true means the sink took every byte, not that they reached
a disk.

- `WavWriter`: the rate is stored as its integer part. `headerPadding` writes a
  `JUNK` chunk so the header can become RF64 in place once the sizes outgrow 32
  bits; without it a write that would take the RIFF size past 4 GB is refused
  without failing the writer. `alwaysRF64` writes RF64 (with `ds64` and the
  extensible format chunk) from the start. Metadata chunks go between the
  format chunk and `data`, or after the data when `metadataBeforeData` is false.
  An unset `channelMask` gives `0x7`, `0x33`, `0x37`, `0x3f`, `0xf7` and `0xff`
  for 3 to 8 channels and the plain format chunk otherwise.
- `AiffWriter`: plain AIFF holds big-endian PCM; AIFF-C adds an `FVER` chunk and
  names its compression in `COMM`. The float depths are always AIFF-C,
  big-endian (`fl32`, `fl64`); `littleEndian` gives `sowt` and needs `pcm16`. A
  write that would take the `FORM` size past 32 bits is refused: false, nothing
  written, the writer still open. No metadata.

## Metadata

`Metadata` holds a WAV file's chunks in file order, each as a plain struct with
every field the chunk stores; a writer writes them in this order. Texts are UTF-8
bytes as stored, with no terminating zero.

- `Bwav` (`bext`): fixed text fields are zero-padded to their width and a longer
  text is cut there, never inside a UTF-8 sequence. `reserved` holds version 2's
  loudness fields.
- `Smpl` (`smpl`): the loop count is `loops.size()`; `samplerDataSize` is written
  as given; `extraBytes` after the loops round-trip verbatim.
- `Inst` (`inst`), `Cue` (`cue `).
- `AssociatedData` (`LIST`/`adtl`): `labl` and `note` entries as `CueLabel`,
  `ltxt` as `CueRegion`, written labels, then notes, then regions.
- `ListInfo` (`LIST`/`INFO`): `InfoEntry` keys such as `IART`, in file order.
- `Acid` (`acid`): `flags` bits are 0x01 one shot, 0x02 root set, 0x04 stretch,
  0x08 disk based; `unknown1` and `unknown2` are undocumented and kept as stored.
- `Trkn`, `Axml` (an XML document such as EBU Core).
- `RawChunk`: any other chunk, its bytes as stored. A `LIST` of another type, or
  one too short for a type, keeps its type at the start of the bytes.
