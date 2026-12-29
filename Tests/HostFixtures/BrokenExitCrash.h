#pragma once

namespace HostFixtures
{

// Keeps the module holding this code loaded until the process exits, whatever
// the host unloads: its static destructors then run at exit, as on macOS,
// rather than inside dlclose (Linux) or FreeLibrary (Windows).
void pinModule();

} // namespace HostFixtures
