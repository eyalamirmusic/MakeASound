#pragma once

#include "ByteStreams.h"
#include "../Common/FilePath.h"

#include <cstdio>

namespace MakeASound::Files
{
class FileSource : public ByteSource
{
public:
    explicit FileSource(const FilePath& path);
    ~FileSource() override;

    FileSource(const FileSource&) = delete;
    FileSource& operator=(const FileSource&) = delete;

    bool isOpen() const noexcept;

    std::int64_t size() const noexcept override;
    int read(std::int64_t offset, Span<std::uint8_t> dest) noexcept override;

private:
    std::FILE* file = nullptr;
    std::int64_t fileSize = 0;
};

// Buffered: check close() before trusting the file.
class FileSink : public ByteSink
{
public:
    explicit FileSink(const FilePath& path);

    // Closes the file if close() was not called; a failure there is lost.
    ~FileSink() override;

    FileSink(const FileSink&) = delete;
    FileSink& operator=(const FileSink&) = delete;

    bool isOpen() const noexcept;

    bool write(Span<const std::uint8_t> bytes) override;
    bool seek(std::int64_t newPosition) override;
    std::int64_t position() const noexcept override;

    // False if the flush or the close failed. Writes after it fail.
    bool close();

private:
    std::FILE* file = nullptr;
    std::int64_t writePosition = 0;
    std::int64_t written = 0;
};
} // namespace MakeASound::Files
