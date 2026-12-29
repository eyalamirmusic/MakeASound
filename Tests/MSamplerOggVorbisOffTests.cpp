// MSampler built without MAKEASOUND_BUILD_OGG_VORBIS: the Ogg Vorbis loaders are
// declared, and load nothing.

#include "FilesTestHelpers.h"

#include <MakeASound/MSampler/MSampler.h>

namespace MSamplerOggVorbisOffTests
{
using namespace nano;
using namespace FilesTestHelpers;

namespace MSampler = MakeASound::MSampler;

namespace
{
auto tOff = test("MSampler/Loading/oggVorbisLoadsNothingWhenNotBuilt") = []
{
    check(!MSampler::canLoadOggVorbis());

    // An Ogg page header: loadAudioFile hands it to loadOggVorbis, which has no
    // decoder here.
    auto bytes = Bytes {'O', 'g', 'g', 'S'};
    bytes.resize(200, 0);
    check(MSampler::loadOggVorbis(bytes.data(), bytes.size()) == nullptr);
    check(MSampler::loadAudioFile(bytes.data(), bytes.size()) == nullptr);
};
} // namespace
} // namespace MSamplerOggVorbisOffTests
