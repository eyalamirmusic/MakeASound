#include "Backtrace.h"

#include <cxxabi.h>
#include <dlfcn.h>
#include <execinfo.h>

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string_view>

namespace MakeASound::Validator
{

namespace
{
std::string demangled(const char* symbol)
{
    auto status = 0;
    auto name = std::unique_ptr<char, decltype(&std::free)>(
        abi::__cxa_demangle(symbol, nullptr, nullptr, &status), &std::free);

    return status == 0 && name != nullptr ? std::string(name.get())
                                          : std::string(symbol);
}

std::string describeFrame(void* address)
{
    auto info = Dl_info();

    if (dladdr(address, &info) == 0)
        return "??";

    auto module = std::string(info.dli_fname != nullptr ? info.dli_fname : "??");
    module = module.substr(module.find_last_of('/') + 1);

    if (info.dli_sname == nullptr)
        return module;

    const auto offset = reinterpret_cast<std::uintptr_t>(address)
                        - reinterpret_cast<std::uintptr_t>(info.dli_saddr);

    return module + ": " + demangled(info.dli_sname) + " + "
           + std::to_string(offset);
}

const void* imageOf(const void* address)
{
    auto info = Dl_info();
    return dladdr(address, &info) != 0 ? info.dli_fbase : nullptr;
}

bool inSystemImage(const void* address)
{
    auto info = Dl_info();

    if (dladdr(address, &info) == 0 || info.dli_fname == nullptr)
        return true;

    const auto path = std::string_view(info.dli_fname);
    return path.starts_with("/usr/lib/") || path.starts_with("/System/")
           || path.starts_with("/lib");
}

void* frameAt(const Backtrace& backtrace, int index)
{
    return backtrace.frames[static_cast<std::size_t>(index)];
}
} // namespace

Backtrace captureBacktrace() noexcept
{
    auto captured = Backtrace();
    captured.depth =
        backtrace(captured.frames.data(), static_cast<int>(captured.frames.size()));
    return captured;
}

Backtrace withoutHostCallers(const Backtrace& backtrace)
{
    const auto* self = imageOf(reinterpret_cast<const void*>(&captureBacktrace));
    auto end = backtrace.depth;

    while (end > 0 && inSystemImage(frameAt(backtrace, end - 1)))
        --end;

    auto hostEnd = end;

    while (hostEnd > 0 && imageOf(frameAt(backtrace, hostEnd - 1)) == self)
        --hostEnd;

    if (hostEnd > 0)
        end = hostEnd + 1;

    auto trimmed = Backtrace();
    trimmed.depth = end;

    for (auto i = 0; i < end; ++i)
        trimmed.frames[static_cast<std::size_t>(i)] = frameAt(backtrace, i);

    return trimmed;
}

std::string describe(const Backtrace& backtrace)
{
    auto text = std::string();

    for (auto i = 0; i < backtrace.depth; ++i)
        text += "\n      " + std::to_string(i) + "  "
                + describeFrame(frameAt(backtrace, i));

    return text;
}

} // namespace MakeASound::Validator
