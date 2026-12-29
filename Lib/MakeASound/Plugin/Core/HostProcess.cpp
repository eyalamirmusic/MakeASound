#include "HostProcess.h"

#include <eacp/Core/Utils/Files.h>

namespace MakeASound
{

std::string hostProcessName()
{
    return eacp::Files::executablePath().stem();
}

} // namespace MakeASound
