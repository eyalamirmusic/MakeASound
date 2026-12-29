#pragma once

#include "../../Common/Common.h"
#include "../../Common/FilePath.h"

#include <string>
#include <string_view>

// What every format's default search folders share (VST3Folders-<os>.cpp,
// CLAPFolders-<os>.cpp), each folder spelled as pathText spells it.
namespace MakeASound::Hosting::SearchFolders
{

// Adds `folder` when it is a directory, normalised (no trailing separator, no
// "." or ".." left), unless it is there.
void addIfPresent(Vector<std::string>& folders, const FilePath& folder);

// Adds each directory $variable lists, in order, split at `separator`, skipping
// empty entries. With `expandHome`, a leading "~" or "~/" is $HOME (not ~user).
void addSearchPath(Vector<std::string>& folders,
                   const char* variable,
                   char separator,
                   bool expandHome = false);

// Adds $variable/below when $variable is set and not empty.
void addBelow(Vector<std::string>& folders,
              const char* variable,
              std::string_view below);

// $HOME/below: $HOME rather than the platform's home folder, which on macOS is a
// sandboxed process's container.
void addBelowHome(Vector<std::string>& folders, std::string_view below);

} // namespace MakeASound::Hosting::SearchFolders
