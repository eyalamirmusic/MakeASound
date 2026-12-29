#pragma once

#include "AAXCommon.h"
#include "../Core/FourCC.h"

#include <string_view>

namespace MakeASound::AAX
{

// The one chunk: the wrapper's Session document.
constexpr AAX_CTypeID chunkId = FourCC("MkaS").toUint32();

// Two chunks a JUCE build of the plugin left in a session, read but never
// listed or written: its plugin state (JucePlugin_AAX_Chunk_Identifier's
// default) and the SDK's controls chunk, normalized values by AAX parameter id.
constexpr AAX_CTypeID juceChunkId = FourCC("juce").toUint32();
constexpr AAX_CTypeID controlsChunkId = FourCC("elck").toUint32();

static_assert(chunkId == 0x4d6b6153 && juceChunkId == 0x6a756365
              && controlsChunkId == 0x656c636b);

// The host sizes fData from GetChunkSize and passes fSize as 0 for the plug-in to
// set, so `document` must be exactly what GetChunkSize reported.
void writeChunk(AAX_SPlugInChunk& chunk, std::string_view document) noexcept;

std::string_view readChunk(const AAX_SPlugInChunk& chunk) noexcept;

// True when both documents hold the same parameter values, the one at `bypassId`
// (an id path, "Group/Name", read by splitIdPath) left out, as the SDK leaves the master bypass out of
// its own compare.
bool sameParameters(std::string_view document,
                    std::string_view other,
                    std::string_view bypassId);

} // namespace MakeASound::AAX
