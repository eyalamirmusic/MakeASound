// MakeASoundFiles built without MAKEASOUND_BUILD_FLAC: a FLAC loads nothing.

#include "FilesTestHelpers.h"

namespace FilesAudioFileLoadingFlacOffTests
{
using namespace nano;
using namespace FilesTestHelpers;

namespace
{
auto tOff = test("Files/Loading/flacLoadsNothingWhenNotBuilt") = []
{
    check(!Files::canLoadFlac());

    auto bytes = Bytes {'f', 'L', 'a', 'C'};
    bytes.resize(200, 0);

    auto source = Files::MemorySource(bytes);
    check(!Files::loadAudioFile(source));
};
} // namespace
} // namespace FilesAudioFileLoadingFlacOffTests
