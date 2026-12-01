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
//   Plugin programs               2  every program's name, five random program
//                                    changes, the starting one back
//   Editor                        2  } the editor opened, cold and warm, and
//   Open editor whilst            4  } while another thread processes
//   processing                       } (EditorTests.h; GUI)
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
//   Editor Automation             5  } ParameterTests.h, with two of its
//   Parameters                    7  } editor tests between them, random
//   Background thread state       7  } values and a state restored with the
//   Parameter thread safety       7  } editor open (EditorTests.h; GUI)
//   Ensuring that the locale does 1  the C locale unchanged by a load,
//   not change during execution      processing and the editor opened
//                                    (ProcessingTests.h)
//   Basic bus                     4  } the counts each bus takes listed, and
//   Bus layout processing         4  } processing in every mono, stereo or
//                                    } off combination taken (BusTests.h)
//   Editor stress                 6  } the editor opened on a released plugin,
//   Editor DPI Awareness          3  } and on Windows DPI unaware
//                                    } (EditorTests.h; GUI)
//   Allocations during process    9  no heap activity in process()
//                                    (ScopedMemoryAllocations; skipped with the
//                                    reason where this process cannot tell)
//   Process called with a larger  8  logged as skipped for every format here,
//   than prepared block size         as pluginval does (ProcessingTests.h)
Catalogue coreTests();

} // namespace MakeASound::Validator
