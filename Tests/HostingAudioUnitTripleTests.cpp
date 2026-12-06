// An Audio Unit identifier as text, "type:subtype:manufacturer" (Hosting/
// AudioUnitTriple.h), on every platform: JUCE's host ids read it everywhere.

#include <MakeASound/Hosting/AudioUnitTriple.h>

#include <NanoTest/NanoTest.h>

namespace HostingAudioUnitTripleTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Hosting;

constexpr auto delay = AudioUnitTriple {"aufx", "dely", "appl"};

static_assert(AudioUnitTriple::parse("aufx:dely:appl") == delay);
static_assert(!AudioUnitTriple::parse("aufx:de:y:appl"));

bool parses(std::string_view text)
{
    return AudioUnitTriple::parse(text).has_value();
}

auto tSpelling =
    test("HostingAudioUnitTriple/anIdentifierIsThreeFourCharacterCodes") = []
{
    check(parses("aufx:dely:appl"));
    check(parses("aumu:dls :appl"));
    check(parses("    :    :    "));

    check(!parses(""));
    check(!parses("aufx:dely"));
    check(!parses("aufx:dely:appl:"));
    check(!parses("aufx-dely-appl"));
    check(!parses("aufx:de:y:appl"));
    check(!parses(":ufx:dely:appl"));
    check(!parses("aufx:dely:app:"));
    check(!parses("/Library/Audio/x.component"));
    check(!parses("au\x01x:dely:appl"));
    check(!parses("aufx:dely:app\x7f"));
    check(!parses("aufx:d\xc3\xa9y:appl"));
    check(!parses(std::string_view {"aufx:d\0ly:appl", 14}));
};

auto tParts = test("HostingAudioUnitTriple/theCodesAreTheTokensInOrder") = []
{
    auto synth = AudioUnitTriple::parse("aumu:dls :appl");

    check(synth.has_value());
    check(synth->type.toUint32() == 0x61756d75u);
    check(synth->subtype == FourCC("dls "));
    check(synth->manufacturer == FourCC("appl"));
};

auto tRoundTrip =
    test("HostingAudioUnitTriple/anIdentifierRoundTripsThroughText") = []
{
    check(delay.toString() == "aufx:dely:appl");

    for (auto text: {"aufx:dely:appl", "aumu:dls :appl", "aumf:Pbfx:ModX"})
    {
        auto triple = AudioUnitTriple::parse(text);

        check(triple.has_value());
        check(triple->toString() == text);
    }
};

} // namespace HostingAudioUnitTripleTests
