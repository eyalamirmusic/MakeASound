#include "BrokenExitCrash.h"

#include <windows.h>

namespace HostFixtures
{

void pinModule()
{
    auto module = HMODULE();

    // Pinned: FreeLibrary no longer unloads it, and it detaches at exit.
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                           | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       reinterpret_cast<LPCWSTR>(&pinModule),
                       &module);
}

} // namespace HostFixtures
