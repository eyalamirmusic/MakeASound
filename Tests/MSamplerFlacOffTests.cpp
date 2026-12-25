// MSampler built without MAKEASOUND_BUILD_FLAC: the FLAC loaders are declared, and
// load nothing.

#include "FilesTestHelpers.h"

#include <MakeASound/MSampler/MSampler.h>

namespace MSamplerFlacOffTests
{
using namespace nano;
using namespace FilesTestHelpers;

namespace MSampler = MakeASound::MSampler;

namespace
{
auto tOff = test("MSampler/Loading/flacLoadsNothingWhenNotBuilt") = []
{
    check(!MSampler::canLoadFlac());

    // The stream marker: loadAudioFile hands it to loadFlac, which has no decoder
    // here.
    auto bytes = Bytes {'f', 'L', 'a', 'C'};
    bytes.resize(200, 0);
    check(MSampler::loadFlac(bytes.data(), bytes.size()) == nullptr);
    check(MSampler::loadAudioFile(bytes.data(), bytes.size()) == nullptr);

    auto source = Files::MemorySource(bytes);
    check(MSampler::loadFlac(source) == nullptr);
};
} // namespace
} // namespace MSamplerFlacOffTests
