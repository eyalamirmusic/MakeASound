#pragma once

// What differs per platform, one TU each: MessageThread-Default/-Linux.cpp.
namespace MakeASound::Detail
{
// Whether eacp's stopEventLoop(), called from inside a nested pump that is about
// to start now, would end that pump alone. True where a stop reaches only the
// innermost runFor (macOS, Windows); on Linux a stop also ends every loop
// around it, so it may only be used when no loop runs yet.
bool canStopNestedPump();
} // namespace MakeASound::Detail
