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
//   Audio processing              3  every rate with every block size: no NaN,
//                                    infinity or subnormal out
//   Fuzz parameters               6  random values while processing
//   Plugin state restoration      6  each value back within 0.1 after a
//                                    restore; at 8 the saved state
//                                    byte-identical
//   Discrete parameter state      8  each discrete value read the same after
//   restoration                      two restores of one state
//   Automation                    3  } pluginval's parameter tests,
//   Parameters                    7  } ParameterTests.h
//   Parameter thread safety       7  }
//   Allocations during process    9  no heap activity in process()
//                                    (ScopedMemoryAllocations; skipped with the
//                                    reason where this process cannot tell)
Catalogue coreTests();

} // namespace MakeASound::Validator
