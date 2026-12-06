// The hosting library's scope guards (Hosting/ScopedFlag.h): a flag set and a
// depth counted for exactly the lifetime of the guard.

#include <MakeASound/Hosting/ScopedFlag.h>

#include <NanoTest/NanoTest.h>

#include <atomic>
#include <optional>

namespace HostingScopedFlagTests
{
using namespace nano;
using namespace MakeASound::Hosting;

namespace
{
auto tFlagScoped = test("HostingScopedFlag/setForItsLifetime") = []
{
    auto flag = std::atomic<bool> {false};

    {
        auto scope = ScopedFlag(flag);
        check(flag.load());
    }

    check(!flag.load());
};

auto tFlagOptional = test("HostingScopedFlag/clearedOnReset") = []
{
    auto flag = std::atomic<bool> {false};
    auto scope = std::optional<ScopedFlag>();

    scope.emplace(flag);
    check(flag.load());

    scope.reset();
    check(!flag.load());
};

auto tCountNests = test("HostingScopedFlag/countNests") = []
{
    auto depth = 0;

    {
        auto outer = ScopedCount(depth);
        check(depth == 1);

        {
            auto inner = ScopedCount(depth);
            check(depth == 2);
        }

        check(depth == 1);
    }

    check(depth == 0);
};
} // namespace
} // namespace HostingScopedFlagTests
