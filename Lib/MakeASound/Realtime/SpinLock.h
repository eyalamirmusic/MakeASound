#pragma once

#include "../Common/Common.h"

namespace MakeASound
{

using ScopedSpinLock = EA::Locks::ScopedSpinLock<EA::Locks::PrimitiveSpinLock>;

struct ScopedTryLock
{
    explicit ScopedTryLock(EA::Locks::PrimitiveSpinLock& lockToUse)
        : lock(lockToUse)
        , held(lockToUse.tryLock())
    {
    }

    ~ScopedTryLock()
    {
        if (held)
            lock.unlock();
    }

    ScopedTryLock(const ScopedTryLock&) = delete;
    ScopedTryLock& operator=(const ScopedTryLock&) = delete;

    EA::Locks::PrimitiveSpinLock& lock;
    bool held {};
};

} // namespace MakeASound
