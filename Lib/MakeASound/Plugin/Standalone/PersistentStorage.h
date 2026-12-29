#pragma once

namespace MakeASound::Standalone
{

// Makes what was just written under the app support directory outlive the
// process. Nothing to do where the file system is the disk; on the web, whose
// file system is in memory, it starts writing that directory to IndexedDB
// (PersistentStorage-Web.js), and returns before that is done.
void flushPersistentStorage() noexcept;

} // namespace MakeASound::Standalone
