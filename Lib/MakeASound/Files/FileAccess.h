#pragma once

#include "../Common/FilePath.h"

#include <cstdint>
#include <cstdio>

namespace MakeASound::Files::Detail
{
// Binary; writing creates or truncates.
std::FILE* openFile(const FilePath& path, bool forWriting);

// whence is SEEK_SET or SEEK_END.
bool seekFile(std::FILE* file, std::int64_t offset, int whence) noexcept;

// -1 on an error.
std::int64_t tellFile(std::FILE* file) noexcept;
} // namespace MakeASound::Files::Detail
