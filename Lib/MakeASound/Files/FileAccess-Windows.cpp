#include "FileAccess.h"

#include <share.h>
#include <stdio.h>

namespace MakeASound::Files::Detail
{
std::FILE* openFile(const FilePath& path, bool forWriting)
{
    auto shareLikePosixFopen = _SH_DENYNO;
    auto mode = forWriting ? L"wb" : L"rb";
    return _wfsopen(path.wide().c_str(), mode, shareLikePosixFopen);
}

bool seekFile(std::FILE* file, std::int64_t offset, int whence) noexcept
{
    return _fseeki64(file, (__int64) offset, whence) == 0;
}

std::int64_t tellFile(std::FILE* file) noexcept
{
    return (std::int64_t) _ftelli64(file);
}
} // namespace MakeASound::Files::Detail
