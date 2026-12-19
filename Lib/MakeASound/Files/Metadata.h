#pragma once

#include "FourCC.h"

#include <array>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace MakeASound::Files
{
// A text longer than its [width] is cut there.
struct Bwav
{
    std::string description; // [256]
    std::string originator; // [32]
    std::string originatorReference; // [32]
    std::string originationDate; // [10] "yyyy-mm-dd"
    std::string originationTime; // [8] "hh:mm:ss"
    std::uint64_t timeReference = 0; // samples since midnight
    std::uint16_t version = 0;
    std::array<std::uint8_t, 64> umid {};
    std::array<std::uint8_t, 190> reserved {};
    std::string codingHistory;

    bool operator==(const Bwav&) const = default;
};

struct SampleLoop
{
    std::uint32_t identifier = 0;
    std::uint32_t type = 0;
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::uint32_t fraction = 0;
    std::uint32_t playCount = 0;

    bool operator==(const SampleLoop&) const = default;
};

struct Smpl
{
    std::uint32_t manufacturer = 0;
    std::uint32_t product = 0;
    std::uint32_t samplePeriod = 0;
    std::uint32_t midiUnityNote = 60;
    std::uint32_t midiPitchFraction = 0;
    std::uint32_t smpteFormat = 0;
    std::uint32_t smpteOffset = 0;
    std::uint32_t samplerDataSize = 0;
    std::vector<SampleLoop> loops;
    std::vector<std::uint8_t> extraBytes;

    bool operator==(const Smpl&) const = default;
};

struct Inst
{
    std::uint8_t unshiftedNote = 60; // MIDI note
    std::int8_t fineTune = 0; // cents
    std::int8_t gain = 0; // dB
    std::uint8_t lowNote = 0;
    std::uint8_t highNote = 127;
    std::uint8_t lowVelocity = 1;
    std::uint8_t highVelocity = 127;

    bool operator==(const Inst&) const = default;
};

struct CuePoint
{
    std::uint32_t identifier = 0;
    std::uint32_t position = 0; // play order
    FourCC chunkId = "data";
    std::uint32_t chunkStart = 0;
    std::uint32_t blockStart = 0;
    std::uint32_t sampleOffset = 0;

    bool operator==(const CuePoint&) const = default;
};

struct Cue
{
    std::vector<CuePoint> points;

    bool operator==(const Cue&) const = default;
};

struct CueLabel
{
    std::uint32_t cuePointId = 0;
    std::string text;

    bool operator==(const CueLabel&) const = default;
};

struct CueRegion
{
    std::uint32_t cuePointId = 0;
    std::uint32_t sampleLength = 0;
    FourCC purpose = "rgn ";
    std::uint16_t country = 0;
    std::uint16_t language = 0;
    std::uint16_t dialect = 0;
    std::uint16_t codePage = 0;
    std::string text;

    bool operator==(const CueRegion&) const = default;
};

struct AssociatedData
{
    std::vector<CueLabel> labels;
    std::vector<CueLabel> notes;
    std::vector<CueRegion> regions;

    bool operator==(const AssociatedData&) const = default;
};

struct InfoEntry
{
    FourCC id;
    std::string value;

    bool operator==(const InfoEntry&) const = default;
};

struct ListInfo
{
    std::vector<InfoEntry> entries;

    bool operator==(const ListInfo&) const = default;
};

struct Acid
{
    std::uint32_t flags = 0;
    std::uint16_t rootNote = 0;
    std::uint16_t unknown1 = 0;
    float unknown2 = 0.0f;
    std::uint32_t numBeats = 0;
    std::uint16_t meterDenominator = 0;
    std::uint16_t meterNumerator = 0;
    float tempo = 0.0f;

    bool operator==(const Acid&) const = default;
};

struct Trkn
{
    std::string text;

    bool operator==(const Trkn&) const = default;
};

struct Axml
{
    std::string xml;

    bool operator==(const Axml&) const = default;
};

// For a LIST of another type, the bytes start with that type.
struct RawChunk
{
    FourCC id;
    std::vector<std::uint8_t> bytes;

    bool operator==(const RawChunk&) const = default;
};

using Chunk = std::variant<Bwav,
                           Smpl,
                           Inst,
                           Cue,
                           AssociatedData,
                           ListInfo,
                           Acid,
                           Trkn,
                           Axml,
                           RawChunk>;

// The chunks in file order, read or to be written.
struct Metadata
{
    std::vector<Chunk> chunks;

    bool empty() const noexcept { return chunks.empty(); }

    // The first chunk of type T.
    template <typename T>
    const T* find() const noexcept
    {
        for (auto& chunk: chunks)
            if (auto* found = std::get_if<T>(&chunk))
                return found;

        return nullptr;
    }

    template <typename T>
    T* find() noexcept
    {
        for (auto& chunk: chunks)
            if (auto* found = std::get_if<T>(&chunk))
                return found;

        return nullptr;
    }

    bool operator==(const Metadata&) const = default;
};
} // namespace MakeASound::Files
