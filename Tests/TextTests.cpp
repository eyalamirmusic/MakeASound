// Tests for MakeASound::Text, the core's ASCII text helpers.

#include <MakeASound/Common/Text.h>
#include <MakeASound/MIDI/MidiInfo.h>

#include <NanoTest/NanoTest.h>

#include <array>
#include <cstdint>
#include <string>

namespace TextTests
{
using namespace nano;
namespace Text = MakeASound::Text;

auto containsCase = test("Core/Text/containsIgnoringCase") = []
{
    check(Text::containsIgnoringCase("1.5 KHz", "khz"));
    check(Text::containsIgnoringCase("Synth|Instrument", "instrument"));
    check(Text::containsIgnoringCase("anything", ""));
    check(Text::containsIgnoringCase("", ""));
    check(!Text::containsIgnoringCase("1500 Hz", "k"));
    check(!Text::containsIgnoringCase("ms", "msec"));
};

auto escapeCase = test("Core/Text/escapeXml") = []
{
    check(Text::escapeXml("a & b <c> \"d\" 'e'")
          == "a &amp; b &lt;c&gt; &quot;d&quot; &apos;e&apos;");
    check(Text::escapeXml("line\nnext\ttab\r") == "line\nnext\ttab\r");
    check(Text::escapeXml(std::string {"bell\x07zero\0end", 13}) == "bell?zero?end");
    check(Text::escapeXml("caf\xC3\xA9") == "caf\xC3\xA9");
};

auto hexCase = test("Core/Text/hexBytes") = []
{
    auto bytes = std::array<std::uint8_t, 3> {0x0a, 0xff, 0x00};

    check(Text::hexBytes(bytes) == "0a ff 00");
    check(Text::hexBytes(bytes, true) == "0A FF 00");
    check(Text::hexBytes({}).empty());
};

auto midiDumpCase = test("Core/Text/formatMessageDumpsLowercaseHex") = []
{
    auto message = MakeASound::MidiMessage {};
    message.bytes = {0x9a, 0x3c, 0x7f};

    check(MakeASound::formatMessage(message)
          == "Note On     ch:11 note:60 vel:127  [9a 3c 7f]");
};
} // namespace TextTests
