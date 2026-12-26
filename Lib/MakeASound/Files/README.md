# Files

`MakeASoundFiles`: WAV and AIFF reading and writing over byte sources and sinks,
built on the core alone, with opt-in FLAC reading and writing and Ogg Vorbis
reading. The umbrella is `<MakeASound/Files/MakeASoundFiles.h>`.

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

`WavReader`, `AiffReader`, `OggVorbisReader` and `FlacReader` share one shape:
`open()` parses the file and returns false (leaving every accessor at its default, 0) for one it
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
- `FlacReader`: native FLAC (not in Ogg), 4 to 32 bits, decoded through libFLAC.
  Built only with `MAKEASOUND_BUILD_FLAC`, so it is not in the umbrella: include
  `FlacReader.h` directly. It streams from the source, which must outlive the
  reader. A stream whose header does not give its length is decoded once from
  start to end at `open()` to find it, and does not open if no audio frame
  decodes. A stated length that could not fit in the file's bytes, even with
  every block as small as FLAC allows, is ignored and found the same way.
  Otherwise the stated length stands, and frames past the end of a file cut
  short read as 0. Every length `open()` reports fits in the file's bytes: a
  stream whose decoded length does not, such as one cut out of the middle of a
  broadcast, does not open. How much of the source one search for a frame may
  read is bounded: when a hostile file uses that up, the block, and more blocks
  each time reading on fails again, reads as 0. Damaged frames read as 0 and the rest still decodes. No tags,
  pictures, cue sheet or channel mask.

## Whole files

`loadAudioFile()` decodes a whole file into a `LoadedAudio`, a `Buffer` and its
sample rate, from a `ByteSource`, a `FilePath` or bytes in memory. It picks the
format from the bytes: FLAC, else WAV, else AIFF; not Ogg Vorbis. It returns
nullopt for anything with no audio to decode, for more samples than a `Buffer`
holds, and when it runs out of memory. FLAC needs `MAKEASOUND_BUILD_FLAC`, which
`canLoadFlac()` reports. An optional second argument is the most seconds to decode
and allocate for; `LoadedAudio::numFramesInFile` is the file's full length.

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
- `FlacWriter`: the same contract, except that the data is never padded. Built
  only with `MAKEASOUND_BUILD_FLAC`: include `FlacWriter.h` directly. 1 to 8
  channels of `pcm16` or `pcm24` (FLAC is integer-only), holding the same samples
  as a WAV of that depth; the rate is stored as its integer part, 1 to 1048575.
  `compressionLevel` is libFLAC's, 0 (fastest) to 8 (smallest). `finish()` patches
  in the totals and the MD5, so the sink must be able to seek. No seektable, and
  no metadata beyond what libFLAC writes itself. libFLAC holds back up to a block
  (1152 frames at levels 0 to 2, 4096 above) before it reaches the sink:
  `framesWritten()` counts the frames `write()` and `writeInt32()` accepted, and
  once the writer has failed only those that reached the sink. After a sink
  failure mid-stream `finish()` returns false and, unlike `WavWriter`'s, cannot
  patch the totals: the header keeps an unknown length and a zero MD5, up to a
  block of accepted frames is missing, and the sink may not be left at the end of
  the file. An exception from the sink comes out of the call that met it: after
  one from `write()` or `writeInt32()` the writer is still open but failed, and
  `finish()` closes it and returns false, or throws if the sink's `seek()` throws
  again; after one from `finish()` it is closed.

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
