#pragma once

namespace MakeASound::MSValidator
{

// The whole tool, over the command line eacp's runConsole stored:
//
//   MSValidator [validate] [options] <plugin>...      validate (the parent)
//   MSValidator list-tests [--strictness-level N]     the catalogue
//   MSValidator --makeasound-validate <request>       a validation worker
//   MSValidator --makeasound-aaxval <bundle> ...      an aaxval worker
//   MSValidator --makeasound-scan <target>            a scan worker
//
// Workers first: their command lines are the protocols', not the tool's. Call
// on the main thread with eacp's event loop available.
int runFromCommandLine();

} // namespace MakeASound::MSValidator
