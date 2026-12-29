// The validator's allocation check where the test binary interposes the
// allocator (Apple and Linux, Tests/CMakeLists.txt): the check is available
// here, passes the VST3 effect fixture and catches the fixture that allocates in
// process().

#include "ValidatorTestHelpers.h"

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/FilePath.h>

#include <string>

#ifndef MAKEASOUND_HOST_FIXTURE_VST3_DIR
#error "MAKEASOUND_HOST_FIXTURE_VST3_DIR must name the fixtures' VST3 folder"
#endif

#ifndef MAKEASOUND_HOST_FIXTURE_BROKEN_DIR
#error "MAKEASOUND_HOST_FIXTURE_BROKEN_DIR must name the broken fixtures' folder"
#endif

namespace ValidatorAllocationTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Validator;
using namespace ValidatorTestHelpers;

namespace
{
std::string bundleIn(const char* folder, const char* name)
{
    return (eacp::FilePath(folder) / (std::string(name) + ".vst3")).str();
}

TestResult allocationResultFor(const std::string& target)
{
    const auto formats = DefaultFormats();
    const auto job = Job {.test = "Allocations during process",
                          .plugin = describe(formats, target),
                          .options = strictOptions(),
                          .seed = 1};
    return runJob(job, coreTests(), formats);
}
} // namespace

auto tAvailable = test("ValidatorAllocation/theCheckIsAvailableInTheTestBinary") = []
{
    const auto& support = allocationChecking();

    if (!support.available)
        std::printf("%s\n", support.reason.c_str());

    check(support.available);
    check(allocationsIn([] {}) == 0);
};

auto tClean = test("ValidatorAllocation/aCleanPluginPasses") = []
{
    const auto result = allocationResultFor(
        bundleIn(MAKEASOUND_HOST_FIXTURE_VST3_DIR, "HostFixtureEffect"));

    if (result.status != Status::passed)
        printResult(result);

    check(result.status == Status::passed);
};

auto tAllocates = test("ValidatorAllocation/aPluginThatAllocatesFails") = []
{
    const auto result = allocationResultFor(
        bundleIn(MAKEASOUND_HOST_FIXTURE_BROKEN_DIR, "HostFixtureBrokenAllocates"));

    if (result.status != Status::failed)
        printResult(result);

    check(result.status == Status::failed);
    check(result.failures == 1);
};

} // namespace ValidatorAllocationTests
