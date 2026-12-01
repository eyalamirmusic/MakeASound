#pragma once

#include "Test.h"

namespace MakeASound::Validator
{

// pluginval's parameter tests (BasicTests.cpp at 286684f), under its names and
// levels, which coreTests() lists among the core tests:
//
//   Automation                    3  32-sample sub-blocks at every rate and
//                                    block size, up to 10 random values before
//                                    each from the audio thread; no NaN or
//                                    infinity out, and from 6 no subnormal
//   Parameters                    7  every automatable parameter but the
//                                    bypass: its info and accessors read
//   Parameter thread safety       7  500 rounds of random values for every
//                                    parameter from the message thread while
//                                    the audio thread sets its own and
//                                    processes 500 blocks
Catalogue parameterTests();

} // namespace MakeASound::Validator
