#pragma once

#include <memory>
#include <utility>

namespace MakeASound::MSampler
{

namespace detail
{
// Hands a copy of `ptr` to the process-wide reaper (MessageThreadPtr.cpp). The
// reaper keeps that copy until a pass on the message thread sees its use_count()
// fall to 1, that is, until the reaper is the last owner, and only then releases it,
// so the object's destructor runs on the message thread. Locks and allocates.
void trackMessageThreadPtr(std::shared_ptr<const void> ptr);
} // namespace detail

// One reaper pass now, on the message thread: releases every tracked object no
// one else owns and returns how many it destroyed. An object that held the last
// reference to another tracked one frees it on the next pass, so loop until it
// returns 0 to drain a chain. Passes run a few times a second anyway while
// anything is tracked; call it for a deterministic release (tests, shutdown).
int reapMessageThreadPtrsNow();

// std::make_shared for an object handed to the audio thread but destroyed only
// on the message thread.
//
// The reaper keeps one reference of its own until everyone else has let go, so
// any other thread, the audio thread included, can copy, move and drop the
// shared_ptr freely: a copy is an atomic increment and a drop an atomic
// decrement, wait-free and allocation-free, and never the last one, so ~T never
// runs there. The reaper releases the object in a pass on the message thread,
// scheduled with eacp's callAfter while anything is tracked.
//
// Every call locks and allocates, so never call it on the audio thread.
//
// The guarantee holds only for a pointer that came from here: a shared_ptr made
// any other way (or a weak_ptr::lock() on the audio thread) can still be the
// last reference wherever it is dropped.
template <typename T, typename... Args>
std::shared_ptr<T> makeMessageThreadPtr(Args&&... args)
{
    auto ptr = std::make_shared<T>(std::forward<Args>(args)...);
    detail::trackMessageThreadPtr(ptr);
    return ptr;
}

} // namespace MakeASound::MSampler
