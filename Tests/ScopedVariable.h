#pragma once

#include <eacp/Core/Utils/Environment.h>

#include <optional>
#include <string>

namespace TestEnvironment
{

// Sets an environment variable for its lifetime, then restores or unsets it.
class ScopedVariable
{
public:
    ScopedVariable(const char* nameToUse, const std::string& value)
        : name(nameToUse)
        , previous(eacp::getEnv(nameToUse))
    {
        eacp::setEnv(name, value);
    }

    ~ScopedVariable()
    {
        if (previous)
            eacp::setEnv(name, *previous);
        else
            eacp::unsetEnv(name);
    }

    ScopedVariable(const ScopedVariable&) = delete;
    ScopedVariable& operator=(const ScopedVariable&) = delete;

private:
    const char* name;
    std::optional<std::string> previous;
};

} // namespace TestEnvironment
