#pragma once

#include "Test.h"

namespace MakeASound::Validator
{

// The core tests, pluginval's under its names and levels, with its known bugs
// fixed (each test's own random sequence, seeded noise, a real subnormal check),
// in pluginval's order:
//
//   Open plugin (cold)            1  a load, timed
//   Open plugin (warm)            1  a second load once the module is loaded
//   Plugin info                   1  what the plugin says it is
//   Plugin state                  2  save, randomise, restore
//   Automatable Parameters        2  every parameter's info and range
//   Audio processing              3  every rate with every block size, released
//                                    between: no NaN, infinity or subnormal out
//                                    (ProcessingTests.h)
//   Non-releasing audio           6  the same with no release between
//   processing                       prepares (ProcessingTests.h)
//   Fuzz parameters               6  random values while processing
//   Plugin state restoration      6  each value back within 0.1 after a
//                                    restore; at 8 the saved state
//                                    byte-identical
//   Discrete parameter state      8  each discrete value read the same after
//   restoration                      two restores of one state
//   Automation                    3  } pluginval's parameter tests,
//   Parameters                    7  } ParameterTests.h
//   Parameter thread safety       7  }
//   Ensuring that the locale does 1  the C locale unchanged by a load and
//   not change during execution      processing (ProcessingTests.h)
//   Basic bus                     4  } the counts each bus takes listed, and
//   Bus layout processing         4  } processing in every mono, stereo or
//                                    } off combination taken (BusTests.h)
//   Allocations during process    9  no heap activity in process()
//                                    (ScopedMemoryAllocations; skipped with the
//                                    reason where this process cannot tell)
//   Process called with a larger  8  logged as skipped for every format here,
//   than prepared block size         as pluginval does (ProcessingTests.h)
Catalogue coreTests();

} // namespace MakeASound::Validator
