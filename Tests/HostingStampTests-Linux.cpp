// A module's stamp on Linux is Unix seconds, as Tamber Plug's macOS databases
// have it, not libstdc++'s file clock count from 2174.

#include <MakeASound/Hosting/MakeASoundHosting.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/FilePath.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/StdPath.h>

#include <chrono>
#include <filesystem>

namespace HostingStampTests
{
using namespace nano;
using namespace MakeASound::Hosting;

namespace
{
// What HostingFixtures.h's Plug database has for its modules.
constexpr auto plugSeconds = std::int64_t {1791931959};

auto tUnix = test("HostingCache/aStampIsUnixSecondsOnLinux") = []
{
    const auto root =
        eacp::FilePath::tempDirectory() / "MakeASoundHostingStampTests";
    eacp::Files::removeAll(root);

    const auto binary =
        root / "Stamped.vst3" / "Contents" / "aarch64-linux" / "Stamped.so";
    eacp::Files::writeFile(binary, "module");

    // eacp cannot set a modification time, so this stays on std::filesystem.
    const auto when = std::chrono::sys_seconds {std::chrono::seconds {plugSeconds}};
    std::filesystem::last_write_time(eacp::toStdPath(binary),
                                     std::chrono::file_clock::from_sys(when));

    check(moduleStamp(binary.str()).lastModified == plugSeconds);
    check(moduleStamp((root / "Stamped.vst3").str()).lastModified == plugSeconds);

    eacp::Files::removeAll(root);
};
} // namespace
} // namespace HostingStampTests
