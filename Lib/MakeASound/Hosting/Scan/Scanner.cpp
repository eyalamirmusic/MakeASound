#include "Scanner.h"
#include "StampClock.h"
#include "../PathText.h"

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/StdPath.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace MakeASound::Hosting
{

namespace
{
namespace fs = std::filesystem;

using eacp::Files::DirectoryEntry;
using eacp::Files::EntryKind;

// Deep enough for any real plugin folder, shallow enough that a pathological
// layout cannot turn the walk into a hang. The visited set already breaks
// symlink loops; this is the second line.
constexpr auto maxWalkDepth = 24;

// The folders inside a bundle that hold the loadable binary, per platform layout.
// Named rather than globbed, so a bundle full of resources costs a few stats.
bool isArchitectureFolder(const std::string& name)
{
    if (name == "MacOS")
        return true;

    return name.find("-win") != std::string::npos
           || name.find("-linux") != std::string::npos;
}

// Each entry directly in `directory`, hidden ones included, in name order. An
// unreadable folder lists nothing, so one locked folder never aborts the sweep of
// the others.
template <typename Visitor>
void forEachChild(const FilePath& directory, Visitor&& visit)
{
    auto options = eacp::Files::DirectoryOptions();
    options.includeHidden = true;

    eacp::Files::forEachEntry(directory,
                              options,
                              [&visit](const DirectoryEntry& entry)
                              {
                                  visit(entry);
                                  return eacp::Files::Visit::next;
                              });
}

// What the entry is once symlinks (and Windows junctions) are resolved, as
// std::filesystem::directory_entry's is_directory() and is_regular_file()
// answered. The entry's own kind settles it when that is a plain file or folder.
bool leadsToDirectory(const DirectoryEntry& entry)
{
    if (entry.kind == EntryKind::directory || entry.kind == EntryKind::file)
        return entry.kind == EntryKind::directory;

    return eacp::Files::isDirectory(entry.path);
}

bool leadsToFile(const DirectoryEntry& entry)
{
    if (entry.kind == EntryKind::directory || entry.kind == EntryKind::file)
        return entry.kind == EntryKind::file;

    return eacp::Files::isFile(entry.path);
}

// Stamps stay on std::filesystem: they are the file clock's seconds, which every
// cache already written holds (StampClock.h).
//
// A time before its epoch is negative, so the first mtime replaces the zero
// rather than losing a max() to it.
void accumulateFile(const FilePath& file, ModuleStamp& stamp, bool& anyTime)
{
    const auto path = eacp::toStdPath(file);
    auto ec = std::error_code();

    if (const auto size = fs::file_size(path, ec); !ec)
        stamp.fileSize += static_cast<std::int64_t>(size);

    ec.clear();

    if (const auto time = fs::last_write_time(path, ec); !ec)
    {
        const auto seconds = toStampSeconds(time);
        stamp.lastModified =
            anyTime ? std::max(stamp.lastModified, seconds) : seconds;
        anyTime = true;
    }
}
} // namespace

ModuleStamp moduleStamp(std::string_view path)
{
    auto stamp = ModuleStamp();
    auto anyTime = false;
    const auto root = FilePath::fromNative(path);

    if (path.empty() || !eacp::Files::exists(root))
        return stamp;

    if (eacp::Files::isFile(root))
    {
        accumulateFile(root, stamp, anyTime);
        return stamp;
    }

    const auto contents = root / "Contents";

    if (!eacp::Files::isDirectory(contents))
    {
        // Not a bundle we recognise: the folder's own mtime is still a stamp.
        auto ec = std::error_code();

        if (const auto time = fs::last_write_time(eacp::toStdPath(root), ec); !ec)
            stamp.lastModified = toStampSeconds(time);

        return stamp;
    }

    // A sum and a maximum, so the order the folders are listed in is moot.
    forEachChild(contents,
                 [&](const DirectoryEntry& entry)
                 {
                     if (!isArchitectureFolder(entry.path.fileName())
                         || !leadsToDirectory(entry))
                         return;

                     forEachChild(entry.path,
                                  [&](const DirectoryEntry& binary)
                                  {
                                      if (leadsToFile(binary))
                                          accumulateFile(
                                              binary.path, stamp, anyTime);
                                  });
                 });

    return stamp;
}

Vector<std::string> findModulesWithExtension(const Vector<std::string>& searchPaths,
                                             std::string_view extension)
{
    // Keyed by pathKey, so this both deduplicates (search paths can overlap, meet
    // through a symlink, or spell one folder two ways on Windows) and sorts. The
    // first spelling found is the one reported; each folder lists in name order,
    // so which one that is no longer depends on the filesystem's own order.
    auto found = std::map<std::string, std::string>();
    auto visited = std::set<std::string>();
    auto pending = std::vector<std::pair<FilePath, int>>();

    const auto add = [&found](const FilePath& path)
    {
        auto text = pathText(path);
        found.emplace(pathKey(text), std::move(text));
    };

    const auto isModule = [&](const FilePath& path)
    { return eacp::Strings::endsWithCaseInsensitive(path.fileName(), extension); };

    // Canonical form, only to break loops. A path the filesystem cannot
    // canonicalise is taken as given: a duplicate visit is cheaper than a hang.
    const auto identityOf = [](const FilePath& path)
    {
        const auto canonical = eacp::Files::canonical(path);

        return pathKey(pathText(canonical.empty() ? path : canonical));
    };

    for (const auto& searchPath: searchPaths)
    {
        if (searchPath.empty())
            continue;

        auto root = FilePath::fromNative(searchPath);

        if (!eacp::Files::exists(root))
            continue;

        if (isModule(root))
            add(root);
        else if (eacp::Files::isDirectory(root))
            pending.emplace_back(std::move(root), 0);
    }

    while (!pending.empty())
    {
        const auto directory = pending.back().first;
        const auto depth = pending.back().second;
        pending.pop_back();

        if (!visited.insert(identityOf(directory)).second)
            continue;

        forEachChild(directory,
                     [&](const DirectoryEntry& entry)
                     {
                         if (isModule(entry.path))
                         {
                             add(entry.path);
                             return;
                         }

                         // Resolving symlinks is how the walk follows them.
                         if (depth + 1 < maxWalkDepth && leadsToDirectory(entry))
                             pending.emplace_back(entry.path, depth + 1);
                     });
    }

    auto result = Vector<std::string>();
    result.reserve(static_cast<int>(found.size()));

    for (const auto& [key, path]: found)
        result.add(path);

    return result;
}

ModuleScan crashedScan(std::string target,
                       std::string error,
                       ModuleStamp stamp,
                       PluginFormat format)
{
    auto scan = ModuleScan();

    scan.format = format;
    scan.path = std::move(target);
    scan.setStamp(stamp);
    scan.crashed = true;
    scan.error = std::move(error);

    return scan;
}

std::string stderrTail(const std::string& text, int maxChars)
{
    auto trimmed = text;

    while (!trimmed.empty()
           && (trimmed.back() == '\n' || trimmed.back() == '\r'
               || trimmed.back() == ' '))
        trimmed.pop_back();

    if (trimmed.empty())
        return {};

    const auto limit = static_cast<std::size_t>(std::max(maxChars, 0));

    if (trimmed.size() > limit)
        trimmed = "..." + trimmed.substr(trimmed.size() - limit);

    return ": " + trimmed;
}

} // namespace MakeASound::Hosting
