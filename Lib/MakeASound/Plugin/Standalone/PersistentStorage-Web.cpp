#include "PersistentStorage.h"

extern "C" void makeasound_sync_storage();

namespace MakeASound::Standalone
{

void flushPersistentStorage() noexcept
{
    makeasound_sync_storage();
}

} // namespace MakeASound::Standalone
