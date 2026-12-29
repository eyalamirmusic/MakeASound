#pragma once

#include "VST3Common.h"
#include "../../MIDI/MIDI.h"

#include "pluginterfaces/vst/ivstevents.h"

#include <optional>

namespace MakeASound::VST3
{

// A controller, channel pressure, bend or program change as VST3 carries it: a
// LegacyMIDICCOutEvent in 7-bit values. nullopt for any other controller number.
std::optional<MIDI::Event> fromLegacyCC(const Vst::LegacyMIDICCOutEvent& cc,
                                        int offset) noexcept;

} // namespace MakeASound::VST3
