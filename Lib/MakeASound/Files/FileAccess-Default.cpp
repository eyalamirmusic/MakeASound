#include "FileAccess.h"

#include <sys/types.h>

namespace MakeASound::Files::Detail
{
static_assert(sizeof(off_t) >= 8, "fseeko/ftello need a 64-bit off_t");

std::FILE* openFile(const FilePath& path, bool forWriting)
{
    return std::fopen(path.c_str(), forWriting ? "wb" : "rb");
}

bool seekFile(std::FILE* file, std::int64_t offset, int whence) noexcept
{
    return fseeko(file, (off_t) offset, whence) == 0;
}

std::int64_t tellFile(std::FILE* file) noexcept
{
    return (std::int64_t) ftello(file);
}
} // namespace MakeASound::Files::Detail
