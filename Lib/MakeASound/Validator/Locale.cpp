#include "Locale.h"

#include <clocale>
#include <cstring>

namespace MakeASound::Validator
{

namespace
{
// Named, so a unity batch keeps it apart from the other files' helpers.
namespace LocaleState
{
// Read at static initialisation, so before main and any plugin's load.
const auto atStartup = currentLocale();
} // namespace LocaleState
} // namespace

std::string currentLocale()
{
    const auto* name = std::setlocale(LC_ALL, nullptr);
    return name != nullptr ? std::string(name) : std::string();
}

const std::string& startupLocale() noexcept
{
    return LocaleState::atStartup;
}

ScopedLocaleRestore::ScopedLocaleRestore()
    : saved(currentLocale())
{
}

ScopedLocaleRestore::~ScopedLocaleRestore()
{
    if (saved.empty())
        return;

    const auto* now = std::setlocale(LC_ALL, nullptr);

    if (now == nullptr || std::strcmp(now, saved.c_str()) != 0)
        std::setlocale(LC_ALL, saved.c_str());
}

} // namespace MakeASound::Validator
