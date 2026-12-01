#pragma once

#include "Test.h"

namespace MakeASound::Validator
{

// More of pluginval's tests, under its names and levels, which coreTests() puts
// in its catalogue where pluginval's order has them:
//
//   Audio processing                 3  every rate with every block size, a
//                                       release before each prepare: no NaN,
//                                       infinity or subnormal out
//   Non-releasing audio processing   6  "Audio processing" with a prepare at
//                                       every spec and no release between
//   Ensuring that the locale does    1  the C locale after a load, a prepare
//   not change during execution         and some processing, and the editor
//                                       opened and closed (unless GUI tests
//                                       are skipped), is the one before the
//                                       load
//   Process called with a larger     8  only logged as skipped: no format the
//   than prepared block size            hosting library loads allows a block
//                                       larger than prepared
Test audioProcessingTest();
Test nonReleasingAudioProcessingTest();
Test localeTest();
Test largerThanPreparedBlockSizeTest();

} // namespace MakeASound::Validator
