#include "BrokenExitCrash.h"

#include <dlfcn.h>

namespace HostFixtures
{

void pinModule()
{
    auto info = Dl_info();

    if (dladdr(reinterpret_cast<void*>(&pinModule), &info) == 0
        || info.dli_fname == nullptr)
        return;

    // A second reference, never closed, that also marks the image
    // RTLD_NODELETE: the host's own dlclose can no longer unload it.
    dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_NODELETE);
}

} // namespace HostFixtures
