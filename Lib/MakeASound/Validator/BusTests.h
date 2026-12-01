#pragma once

#include "Test.h"

namespace MakeASound::Validator
{

// pluginval's BusTests.cpp, under its names and levels, in its order; coreTests()
// puts them after the locale test, where pluginval registers them:
//
//   Basic bus                4  the channel counts each bus takes listed (as
//                              pluginval's named and discrete layouts), every
//                              bus enabled, the non-main ones disabled, and
//                              the layout the plugin started in restored
//   Bus layout processing    4  every combination of off, mono and stereo on
//                              up to 6 buses (the main output never off, nor
//                              an effect's main input), each one the plugin
//                              takes prepared and processed for 4 blocks;
//                              expects nothing but survival
//
// A layout is channel counts here, so the named layouts are those counts' names
// (JUCE's named set of each count from 1 to 8): see plan.md, phase 2.
Catalogue busTests();

} // namespace MakeASound::Validator
