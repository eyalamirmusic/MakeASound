#pragma once

#include "../Common/Common.h"

#include <cstdint>

namespace MakeASound::Files
{
class ByteSource
{
public:
    virtual ~ByteSource() = default;

    virtual std::int64_t size() const noexcept = 0;

    // Returns the bytes copied: short at the end, 0 past it or on an error.
    virtual int read(std::int64_t offset, Span<std::uint8_t> dest) noexcept = 0;
};

// Seekable, so a writer can patch its header once the sizes are known.
class ByteSink
{
public:
    virtual ~ByteSink() = default;

    // Overwrites at the position, extends past the end and advances.
    virtual bool write(Span<const std::uint8_t> bytes) = 0;

    // Only to an offset already written, or the end; otherwise false.
    virtual bool seek(std::int64_t newPosition) = 0;

    virtual std::int64_t position() const noexcept = 0;
};
} // namespace MakeASound::Files
