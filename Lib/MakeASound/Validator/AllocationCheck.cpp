#include "AllocationCheck.h"

#include <ScopedMemoryAllocations/Allocations.h>

#include <atomic>
#include <cstdlib>
#include <new>

namespace MakeASound::Validator
{

namespace
{
std::atomic<int> violations {0};

AllocationSupport probeAllocationChecking()
{
    // Through volatile pointers, so the compiler can neither see nor elide the
    // pair the way it may a bare new and delete.
    auto* volatile allocate = &std::malloc;
    auto* volatile release = &std::free;
    auto* volatile allocateNew =
        static_cast<void* (*)(std::size_t)>(&::operator new);
    auto* volatile releaseNew = static_cast<void (*)(void*)>(&::operator delete);

    auto mallocCount = 0;
    auto newCount = 0;

    {
        auto watch = AllocationWatch();
        release(allocate(16));
        mallocCount = watch.count();
    }

    {
        auto watch = AllocationWatch();
        releaseNew(allocateNew(16));
        newCount = watch.count();
    }

    if (mallocCount > 0 && newCount > 0)
        return {true, {}};

    if (mallocCount > 0)
        return {false,
                "malloc is interposed in this process but operator new is not, so "
                "allocations through new would go unseen"};

    return {false,
            "this process does not interpose the allocator: ScopedMemoryAllocations "
            "needs dlsym(RTLD_NEXT), which Windows lacks, and is inert in a binary "
            "built without SCOPED_ALLOCATIONS_TEST"};
}
} // namespace

const AllocationSupport& allocationChecking()
{
    static const auto support = probeAllocationChecking();
    return support;
}

AllocationWatch::AllocationWatch(bool recordBacktraces)
    : startCount(violations.load())
{
    if (recordBacktraces)
        EA::Allocations::setViolationHandler(
            [this]
            {
                ++violations;
                recorded.add(captureBacktrace());
            });
    else
        EA::Allocations::setViolationHandler([] { ++violations; });

    previouslyAllowed = EA::Allocations::isAllowedToAllocate();
    EA::Allocations::setAllowedToAllocate(false);
}

AllocationWatch::~AllocationWatch()
{
    EA::Allocations::setAllowedToAllocate(previouslyAllowed);
    EA::Allocations::setViolationHandler({});
}

int AllocationWatch::count() const noexcept
{
    return violations.load() - startCount;
}

const Vector<Backtrace>& AllocationWatch::backtraces() const noexcept
{
    return recorded;
}

} // namespace MakeASound::Validator
