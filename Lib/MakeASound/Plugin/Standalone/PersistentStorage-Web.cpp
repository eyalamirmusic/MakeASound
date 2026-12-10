#include "PersistentStorage.h"

#include <emscripten/em_js.h>

// Absent under node, where the pre-js mounts nothing.
EM_JS(void, makeasound_sync_storage, (), {
    if (Module['makeAsoundSyncStorage'])
        Module['makeAsoundSyncStorage']();
});

namespace MakeASound::Standalone
{

void flushPersistentStorage() noexcept
{
    makeasound_sync_storage();
}

} // namespace MakeASound::Standalone
