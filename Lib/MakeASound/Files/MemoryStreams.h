#pragma once

#include "ByteStreams.h"

#include <vector>

namespace MakeASound::Files
{
class MemorySource : public ByteSource
{
public:
    MemorySource() = default;

    explicit MemorySource(std::vector<std::uint8_t> bytesToOwn);

    // The bytes must outlive the source.
    explicit MemorySource(Span<const std::uint8_t> bytesToView) noexcept;

    MemorySource(const MemorySource&) = delete;
    MemorySource& operator=(const MemorySource&) = delete;

    std::int64_t size() const noexcept override;
    int read(std::int64_t offset, Span<std::uint8_t> dest) noexcept override;

private:
    std::vector<std::uint8_t> owned;
    Span<const std::uint8_t> view;
};

class MemorySink : public ByteSink
{
public:
    MemorySink() = default;

    bool write(Span<const std::uint8_t> bytes) override;
    bool seek(std::int64_t newPosition) override;
    std::int64_t position() const noexcept override;

    const std::vector<std::uint8_t>& getData() const noexcept;

    // Leaves the sink empty, at position 0.
    std::vector<std::uint8_t> takeData() noexcept;

private:
    std::vector<std::uint8_t> data;
    std::int64_t writePosition = 0;
};
} // namespace MakeASound::Files
