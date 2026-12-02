#pragma once

#include "Backtrace.h"
#include "../Common/Common.h"

#include <string>

namespace MakeASound::Validator
{

// Realtime allocation checks, over ScopedMemoryAllocations. This library is the
// one place outside the tests that links it, deliberately: see
// CMake/FindScopedMemoryAllocations.cmake.
//
// The interposers (malloc, calloc, realloc, free, posix_memalign and the global
// new and delete) are compiled into the EXECUTABLE that links MakeASoundValidator,
// never into the library's archive, and are live only where
// ScopedMemoryAllocations builds them (SCOPED_ALLOCATIONS_TEST, on by default,
// needs dlsym(RTLD_NEXT): Apple and Linux, never Windows). What they see:
//
// - Everything the executable's own code allocates.
// - A loaded plugin's operator new and delete on macOS only while the
//   executable EXPORTS its operator new and delete: dyld coalesces those weak
//   definitions process-wide onto the executable's exported copy.
//   makeasound_enable_hosting() seals an executable's exports
//   (-no_exported_symbols), which hides them, so a validator executable must not
//   use it as is: export at least the operator new and delete family, or nothing
//   a plugin allocates through new is counted.
// - A plugin's direct malloc on macOS: never (two-level namespace binds it to
//   libSystem). On Linux an executable's malloc interposes for every shared
//   object, so a plugin's malloc and new are both counted.
//
// allocationChecking() tells, at run time, whether this process counts its own
// allocations at all, so a test reports "skipped: why" rather than a clean pass
// because nothing was watching.
struct AllocationSupport
{
    bool available = false;
    std::string reason; // set when not available
};

// Probes the interposers once (an allocation under a ban must be counted) and
// remembers the answer. Any thread.
const AllocationSupport& allocationChecking();

// Counts heap activity (an allocation or a free) on the calling thread while it
// is alive, and with `recordBacktraces` keeps the stack of each. One at a time
// per process: the violation handler is a global. Make and destroy it on the
// thread it measures; count() is any thread's, backtraces() the measured
// thread's or any thread's once it is done.
class AllocationWatch
{
public:
    explicit AllocationWatch(bool recordBacktraces = false);
    ~AllocationWatch();

    AllocationWatch(const AllocationWatch&) = delete;
    AllocationWatch& operator=(const AllocationWatch&) = delete;

    int count() const noexcept;
    const Vector<Backtrace>& backtraces() const noexcept;

private:
    bool previouslyAllowed = true;
    int startCount = 0;
    Vector<Backtrace> recorded;
};

// Runs `fn` under an AllocationWatch and returns what it counted.
template <typename Fn>
int allocationsIn(Fn&& fn)
{
    auto watch = AllocationWatch();
    fn();
    return watch.count();
}

struct AllocationsSeen
{
    int count = 0;
    Vector<Backtrace> backtraces;
};

// Runs `fn` under an AllocationWatch that records backtraces.
template <typename Fn>
AllocationsSeen allocationsWithBacktracesIn(Fn&& fn)
{
    auto watch = AllocationWatch(true);
    fn();
    return {.count = watch.count(), .backtraces = watch.backtraces()};
}

} // namespace MakeASound::Validator
