#pragma once

#include <string>

namespace MakeASound::Validator
{

// The process's C locale, as setlocale(LC_ALL, nullptr) names it; empty if it
// names none.
std::string currentLocale();

// The C locale this process started with, read during static initialisation as
// pluginval reads it: before main, before any plugin is loaded.
const std::string& startupLocale() noexcept;

// Remembers the C locale when made and sets it back when destroyed, if it has
// changed in between. A plugin may switch the process's locale (setlocale is
// process-wide) when it is loaded or created; around each job and each scan in
// a process that loads more than one plugin, this keeps one plugin's change
// from leaking into the next plugin's results or the host's own number
// formatting ("0,5" for one half).
class ScopedLocaleRestore
{
public:
    ScopedLocaleRestore();
    ~ScopedLocaleRestore();

    ScopedLocaleRestore(const ScopedLocaleRestore&) = delete;
    ScopedLocaleRestore& operator=(const ScopedLocaleRestore&) = delete;

private:
    std::string saved;
};

} // namespace MakeASound::Validator
