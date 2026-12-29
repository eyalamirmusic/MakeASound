#pragma once

#include <cstdint>

#if defined(__SSE2__) || defined(_M_X64) || defined(_M_AMD64)
#define MAKEASOUND_DENORMALS_X86 1
#include <xmmintrin.h>
#elif defined(__aarch64__)
#define MAKEASOUND_DENORMALS_ARM64 1
#endif

namespace MakeASound
{

// Flushes denormals to zero while alive, then restores the previous mode.
class ScopedNoDenormals
{
public:
    ScopedNoDenormals() noexcept
    {
#if defined(MAKEASOUND_DENORMALS_X86)
        saved = _mm_getcsr();
        _mm_setcsr(saved | flushBits);
#elif defined(MAKEASOUND_DENORMALS_ARM64)
        saved = readFpcr();
        writeFpcr(saved | fpcrFlushToZeroBit);
#endif
    }

    ~ScopedNoDenormals() noexcept
    {
#if defined(MAKEASOUND_DENORMALS_X86)
        _mm_setcsr(saved);
#elif defined(MAKEASOUND_DENORMALS_ARM64)
        writeFpcr(saved);
#endif
    }

    ScopedNoDenormals(const ScopedNoDenormals&) = delete;
    ScopedNoDenormals& operator=(const ScopedNoDenormals&) = delete;

private:
#if defined(MAKEASOUND_DENORMALS_X86)
    static constexpr unsigned int mxcsrFlushToZeroBit = 0x8000u;
    static constexpr unsigned int mxcsrDenormalsAreZeroBit = 0x0040u;
    static constexpr unsigned int flushBits =
        mxcsrFlushToZeroBit | mxcsrDenormalsAreZeroBit;

    unsigned int saved = 0;

#elif defined(MAKEASOUND_DENORMALS_ARM64)
    static constexpr std::uint64_t fpcrFlushToZeroBit = std::uint64_t {1} << 24;

    static std::uint64_t readFpcr() noexcept
    {
        auto value = std::uint64_t {};
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(value) : : "memory");
        return value;
    }

    static void writeFpcr(std::uint64_t value) noexcept
    {
        __asm__ __volatile__("msr fpcr, %0" : : "r"(value) : "memory");
    }

    std::uint64_t saved = 0;
#endif
};

} // namespace MakeASound
