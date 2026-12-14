#pragma once

#include "Speech.h"

// The platform's half of Speech.h, besides the public queries it defines itself:
// Speech-Apple.mm, or Speech-Default.cpp everywhere else.
namespace MakeASound::Speech::Detail
{
// Asks for what getAuthorizationStatus(input) lacks and answers once, from any
// thread, possibly from inside the call. Reached on the main thread, never while
// headless.
void requestAuthorizationNative(AudioInput input, AuthorizationCallback onResult);
} // namespace MakeASound::Speech::Detail
