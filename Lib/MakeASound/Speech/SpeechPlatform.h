#pragma once

#include "Speech.h"

namespace MakeASound::Speech::Detail
{
// Main thread, not headless. Answers once, on any thread, maybe inside the call.
void requestAuthorizationNative(AudioInput input, AuthorizationCallback onResult);
} // namespace MakeASound::Speech::Detail
