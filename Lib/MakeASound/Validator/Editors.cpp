#include "Editors.h"

namespace MakeASound::Validator
{

std::string EditorSupport::whyUnavailable() const
{
    if (!unavailableReason.empty())
        return unavailableReason;

    return "this run has no editor support (no editor factory or no windows)";
}

} // namespace MakeASound::Validator
