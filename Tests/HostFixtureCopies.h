#pragma once

// A fixture plugin copied under a folder whose name is not ASCII, for the cases
// that scan and load from such a path. The folder is U+00DC n U+00EF c U+00F8 d
// U+00E9 - U+65E5 U+672C: Latin-1 letters every Western code page has, and two
// CJK ones a Western code page lacks.

#include <eacp/Core/Utils/FilePath.h>
#include <eacp/Core/Utils/Files.h>

#include <string>

namespace MakeASound::HostFixtureCopies
{
// Spelled as a u8 literal so the bytes are UTF-8 whatever the compiler's
// execution character set.
inline eacp::FilePath nonAsciiFolderName()
{
    return eacp::FilePath(
        reinterpret_cast<const char*>(u8"Ünïcødé-日本"));
}

// Copies <fixtureFolder>/<name>.vst3 into <root>/<non-ASCII folder>/, after
// removing whatever an earlier run left in root, and returns the copy's path as
// UTF-8. A module a previous run still had loaded may keep a file locked, so the
// removal is best effort, and a copy that fails returns an empty path, which the
// case's own checks then report, rather than throwing out of it. The copy's
// destination is a fresh path under the emptied root, so Files::copyDirectory
// replacing what is at it removes nothing an earlier step made.
inline std::string copyIntoNonAsciiFolder(const eacp::FilePath& fixtureFolder,
                                          const std::string& name,
                                          const eacp::FilePath& root)
{
    eacp::Files::removeAll(root);

    const auto folder = root / nonAsciiFolderName();
    const auto bundle = folder / (name + ".vst3");
    eacp::Files::createDirectories(folder);

    const auto copied =
        eacp::Files::copyDirectory(fixtureFolder / (name + ".vst3"), bundle);

    return copied ? bundle.str() : std::string();
}
} // namespace MakeASound::HostFixtureCopies
