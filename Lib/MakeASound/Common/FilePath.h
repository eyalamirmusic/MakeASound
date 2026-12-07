#pragma once

// eacp's path type, under the library's namespace: UTF-8 text with '/'
// separators on every platform. eacp::Files holds the disk operations, and
// eacp/Core/Utils/StdPath.h's toStdPath() is the way back to std::filesystem.

#include <eacp/Core/Utils/FilePath.h>

namespace MakeASound
{
using eacp::FilePath;
}
