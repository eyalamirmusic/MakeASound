// The standalone core, which needs no window: StandaloneProcessor driven by
// Engine with a synthetic AudioCallbackInfo, the sender thread over a virtual-port
// loopback, the settings file and StandaloneHost.

#include "FakeDeviceBackend.h"
#include "TestPlugins.h"
#include "JuceFixtures.h"
#include "MidiRequirement.h"

#include <MakeASound/Plugin/Standalone/StandaloneProcessor.h>
#include <MakeASound/Plugin/Standalone/MidiSender.h>
#include <MakeASound/Plugin/Standalone/Settings.h>
#include <MakeASound/Plugin/Standalone/StandaloneHost.h>

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/TemporaryFile.h>
#include <eacp/Core/Utils/Time.h>
#include <eacp/Core/Threads/Thread.h>
#include <eacp/Core/Threads/ThreadUtils.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace MakeASound::Standalone
{
struct StandaloneHostTestAccess
{
    // Before start(): the host as it would be constructed over these backends.
    static void replaceBackends(StandaloneHost& host,
                                EA::OwnedVector<DeviceBackend>&& backends)
    {
        DeviceBackendTestAccess::replace(host.deviceManager, std::move(backends));
        host.pickedBackend.reset();
        host.restoreSession();
    }
};
} // namespace MakeASound::Standalone

namespace StandaloneTests
{
using namespace nano;
using namespace TestPlugins;
using namespace MakeASound::Standalone;

// Tests live in an anonymous namespace: NanoTest registers a case by
// constructing a namespace-scope variable, so two files naming one the same way
// would otherwise collide at link time.
namespace
{
constexpr auto sampleRate = 48000;
constexpr auto garbage = 7.f;

float inputAt(int channel, int sample) noexcept
{
    return static_cast<float>(channel * 100 + sample + 1);
}

struct FakeStream
{
    FakeStream(int numInputs, int numOutputs)
        : inputs(numInputs, std::vector<float>(blockSize))
        , outputs(numOutputs, std::vector<float>(blockSize, garbage))
    {
        for (auto ch = 0; ch < numInputs; ++ch)
        {
            for (auto s = 0; s < blockSize; ++s)
                inputs[ch][s] = inputAt(ch, s);

            inputTable.push_back(inputs[ch].data());
        }

        for (auto& channel: outputs)
            outputTable.push_back(channel.data());
    }

    void run(Engine& engine, bool dirty = false)
    {
        auto info = AudioCallbackInfo {};
        info.numInputs = static_cast<int>(inputs.size());
        info.numOutputs = static_cast<int>(outputs.size());
        info.inputChannels = inputTable.empty() ? nullptr : inputTable.data();
        info.outputChannels = outputTable.empty() ? nullptr : outputTable.data();
        info.numSamples = blockSize;
        info.sampleRate = sampleRate;
        info.maxBlockSize = blockSize;
        info.dirty = dirty;
        engine.process(info);
    }

    std::vector<std::vector<float>> inputs;
    std::vector<std::vector<float>> outputs;
    std::vector<float*> inputTable;
    std::vector<float*> outputTable;
};

template <typename PluginT>
struct Rig
{
    PluginT& plugin() { return static_cast<PluginT&>(wrapper.plugin()); }

    DeviceManager devices;
    MidiManager midi;
    Engine engine {devices, midi};
    MidiSender sender {midi};
    PluginWrapper wrapper {EA::makeOwned<PluginT>(), PluginFormat::Standalone};
    StandaloneProcessor processor {wrapper, sender};
};

auto tEffectBlock = test("Standalone/anEffectHearsTheInputInItsOutput") = []
{
    auto rig = Rig<GainPlugin> {};
    rig.plugin().params.gain.setValue(-6.f);
    auto gain = rig.plugin().params.gain.gain();

    auto stream = FakeStream {2, 4};

    rig.engine.prepare(rig.processor, sampleRate, blockSize);
    stream.run(rig.engine, true);

    auto& plugin = rig.plugin();
    check(plugin.processed == 1);
    check(plugin.seenInput[0][0] == inputAt(0, 0));
    check(plugin.seenInput[1][blockSize - 1] == inputAt(1, blockSize - 1));

    // The wrapper's copy reached the plugin before its gain did.
    check(plugin.seenOutput[0][3] == inputAt(0, 3));

    auto scaled = true;

    for (auto ch = 0; ch < 2; ++ch)
        for (auto s = 0; s < blockSize; ++s)
            scaled = scaled && stream.outputs[ch][s] == inputAt(ch, s) * gain;

    auto cleared = true;

    for (auto ch = 2; ch < 4; ++ch)
        for (auto s = 0; s < blockSize; ++s)
            cleared = cleared && stream.outputs[ch][s] == 0.f;

    check(scaled);
    check(cleared);
};

auto tEffectPrepare = test("Standalone/prepareReachesThePluginAsStandalone") = []
{
    auto rig = Rig<GainPlugin> {};

    check(rig.processor.getBusLayout() == rig.wrapper.busLayout());

    rig.engine.prepare(rig.processor, sampleRate, blockSize);

    auto& plugin = rig.plugin();
    check(plugin.formatAtPrepare == PluginFormat::Standalone);
    check(plugin.spec.sampleRate == sampleRate);
    check(plugin.spec.maxBlockSize == blockSize);
    check(plugin.spec.layout == BusLayout::stereoInOut());
};

auto tEffectReset = test("Standalone/aDirtyBlockResetsThePlugin") = []
{
    auto rig = Rig<GainPlugin> {};
    auto stream = FakeStream {2, 2};

    rig.engine.prepare(rig.processor, sampleRate, blockSize);
    stream.run(rig.engine, true);
    stream.run(rig.engine);

    check(rig.plugin().resets == 1);

    stream.run(rig.engine, true);

    check(rig.plugin().resets == 2);
    check(rig.plugin().processed == 3);
};

auto tMonoMic = test("Standalone/aMonoMicReachesBothSidesOfTheBus") = []
{
    auto rig = Rig<GainPlugin> {};
    auto stream = FakeStream {1, 2};

    rig.engine.prepare(rig.processor, sampleRate, blockSize);
    stream.run(rig.engine, true);

    check(stream.outputs[0][5] == inputAt(0, 5));
    check(stream.outputs[1][5] == inputAt(0, 5));
};

bool allZero(const std::array<Block, 2>& channels)
{
    return std::ranges::all_of(
        channels,
        [](const Block& block)
        { return std::ranges::all_of(block, [](float s) { return s == 0.f; }); });
}

auto tMutedInput = test("Standalone/aMutedInputReachesThePluginAsSilence") = []
{
    auto rig = Rig<GainPlugin> {};
    auto stream = FakeStream {2, 2};
    auto& plugin = rig.plugin();

    check(!rig.processor.isInputMuted());
    rig.processor.setInputMuted(true);
    check(rig.processor.isInputMuted());

    rig.engine.prepare(rig.processor, sampleRate, blockSize);
    stream.run(rig.engine, true);

    // Neither the plugin's input nor the dry copy in its output heard the
    // device, and the device's own buffers are as they were.
    check(plugin.processed == 1);
    check(allZero(plugin.seenInput));
    check(allZero(plugin.seenOutput));
    check(stream.outputs[0][5] == 0.f);
    check(stream.outputs[1][blockSize - 1] == 0.f);
    check(stream.inputs[0][5] == inputAt(0, 5));

    stream.run(rig.engine);
    check(allZero(plugin.seenInput));

    rig.processor.setInputMuted(false);
    stream.run(rig.engine);

    check(plugin.seenInput[0][5] == inputAt(0, 5));
    check(stream.outputs[1][5] == inputAt(1, 5));
};

auto tTestTone = test("Standalone/aTestToneIsAddedToEveryOutputForASecond") = []
{
    auto rig = Rig<SynthPlugin> {};
    auto stream = FakeStream {0, 2};

    rig.engine.prepare(rig.processor, sampleRate, blockSize);
    stream.run(rig.engine, true);
    stream.run(rig.engine);

    // What the plugin writes with no notes, block after block.
    auto plain = stream.outputs;

    auto tone = [&](int channel, int sample)
    { return stream.outputs[channel][sample] - plain[channel][sample]; };

    auto silent = [&]
    {
        for (auto ch = 0; ch < 2; ++ch)
            for (auto s = 0; s < blockSize; ++s)
                if (tone(ch, s) != 0.f)
                    return false;

        return true;
    };

    stream.run(rig.engine);
    check(silent(), "nothing until asked");

    rig.processor.playTestTone();
    stream.run(rig.engine);

    // A sine from zero, fading in, the same on both channels and never past
    // half scale.
    auto peak = 0.f;

    for (auto s = 0; s < blockSize; ++s)
    {
        check(tone(0, s) == tone(1, s));
        peak = std::max(peak, std::abs(tone(0, s)));
    }

    check(tone(0, 0) == 0.f);
    check(peak > 0.f && peak <= 0.5f);

    // Gone after a second of blocks.
    auto blocksInASecond = (sampleRate + blockSize - 1) / blockSize;

    for (auto i = 1; i < blocksInASecond; ++i)
        stream.run(rig.engine);

    stream.run(rig.engine);
    check(silent(), "over after a second");
};

auto tInjected = test("Standalone/anInjectedEventLandsAtOffsetZero") = []
{
    auto rig = Rig<SynthPlugin> {};
    auto stream = FakeStream {0, 2};

    rig.engine.prepare(rig.processor, sampleRate, blockSize);
    stream.run(rig.engine, true);

    check(rig.processor.injectMidi(MIDI::Event::noteOn(0, 64, 1.f, 40)));
    stream.run(rig.engine);

    auto& plugin = rig.plugin();
    check(plugin.numEvents == 1);
    check(plugin.events[0].isNoteOn());
    check(plugin.events[0].asNoteOn()->pitch == 64);
    check(plugin.events[0].sampleOffset == 0);
    check(stream.outputs[0][0] == 0.f);

    stream.run(rig.engine);
    check(plugin.numEvents == 0);
};

auto tInjectedFull = test("Standalone/injectionRefusesPastTheQueue") = []
{
    auto rig = Rig<SynthPlugin> {};
    auto accepted = 0;

    for (auto i = 0; i < 300; ++i)
        accepted +=
            rig.processor.injectMidi(MIDI::Event::noteOn(0, 60, 1.f)) ? 1 : 0;

    check(accepted == 256);
};

const std::string loopbackName = "MakeASound Standalone Test";

// Where a case below finds no virtual port or hears nothing back: a skip, or a
// failure when MAKEASOUND_REQUIRE_MIDI=1 (see MidiRequirement.h).
using MidiRequirement::measured;
using MidiRequirement::unavailable;

constexpr auto noVirtualPorts = "no virtual MIDI ports";
constexpr auto portNeverSeen = "the other client's virtual port never appeared";

bool openOutputTo(MidiManager& midi, const std::string& name)
{
    for (const auto& port: midi.getOutputPorts())
        if (port.name.find(name) != std::string::npos)
            return midi.openOutput(port.id) == Error::NoError;

    return false;
}

auto tHardwareAndInjected =
    test("Standalone/hardwareAndInjectedMidiReachThePluginInOrder") = []
{
    auto rig = Rig<SynthPlugin> {};

    if (!rig.midi.isAvailable() || !rig.midi.openVirtualInput(loopbackName))
        return unavailable(noVirtualPorts);

    if (!openOutputTo(rig.midi, loopbackName))
        return unavailable(portNeverSeen);

    auto stream = FakeStream {0, 2};

    rig.engine.prepare(rig.processor, sampleRate, blockSize);
    stream.run(rig.engine, true);

    auto sent = rig.midi.sendMessage(MIDI::Event::noteOn(0, 60, 1.f));
    eacp::Time::sleepMS(10);
    rig.processor.injectMidi(MIDI::Event::controlChange(0, 7, 0.5f, 30));

    auto hardware = 0;
    auto injected = 0;
    auto injectedAtZero = true;
    auto sorted = true;
    auto& plugin = rig.plugin();

    for (auto block = 0; block < 200 && (hardware == 0 || injected == 0); ++block)
    {
        stream.run(rig.engine);

        for (auto i = 0; i < plugin.numEvents; ++i)
        {
            const auto& event = plugin.events[i];

            if (i > 0)
                sorted = sorted
                         && plugin.events[i - 1].sampleOffset <= event.sampleOffset;

            if (event.isNoteOn())
                ++hardware;

            if (event.isControlChange())
            {
                ++injected;
                injectedAtZero = injectedAtZero && event.sampleOffset == 0;
            }
        }

        eacp::Time::sleepMS(2);
    }

    rig.midi.closeOutput();
    rig.midi.closeAllInputs();

    check(injected == 1);
    check(injectedAtZero);
    check(sorted);

    if (sent != Error::NoError || hardware == 0)
        return unavailable("the loopback note never arrived");

    measured();
    check(hardware == 1);
};

auto tMidiOut = test("Standalone/theEchoedMidiOutLeavesThroughTheSender") = []
{
    auto receiver = MidiManager {};
    auto noteOns = std::atomic<int> {0};
    auto receiverName = loopbackName + " Receiver";

    if (!receiver.isAvailable())
        return unavailable(noVirtualPorts);

    auto opened = receiver.openVirtualInput(
        receiverName,
        [&](const MidiMessage& message)
        {
            if (!message.bytes.empty() && (message.bytes[0] & 0xF0) == 0x90)
                ++noteOns;
        });

    if (!opened)
        return unavailable(noVirtualPorts);

    auto rig = Rig<SynthPlugin> {};

    if (!openOutputTo(rig.midi, receiverName))
        return unavailable(portNeverSeen);

    auto stream = FakeStream {0, 2};

    rig.engine.prepare(rig.processor, sampleRate, blockSize);
    stream.run(rig.engine, true);

    rig.sender.start();
    rig.sender.start();
    check(rig.sender.isRunning());

    rig.processor.injectMidi(MIDI::Event::noteOn(0, 67, 1.f));
    stream.run(rig.engine);

    for (auto wait = 0; wait < 400 && noteOns == 0; ++wait)
        eacp::Time::sleepMS(5);

    rig.sender.stop();
    rig.sender.stop();
    check(!rig.sender.isRunning());

    rig.midi.closeOutput();
    receiver.closeAllInputs();

    measured();
    check(noteOns == 1);
};

auto tSenderNoOutput = test("Standalone/theSenderDropsWithNoOutputOpen") = []
{
    auto midi = MidiManager {};
    auto sender = MidiSender {midi};

    sender.start();

    auto accepted = 0;

    for (auto i = 0; i < 10; ++i)
        accepted += sender.push(MIDI::Event::noteOn(0, 60, 1.f)) ? 1 : 0;

    eacp::Time::sleepMS(20);
    sender.stop();

    check(accepted == 10);
    check(!midi.isOutputOpen());
};

// Settings.

// A folder of its own per instance: ctest runs every case in a process of its
// own, in parallel under -j, and one shared folder had each case's constructor
// and destructor delete the files another case was in the middle of reading.
struct TempFile
{
    eacp::TemporaryFile folder {"-MakeASoundStandaloneTests"};
    eacp::FilePath directory = folder.path();
    std::string path = (directory / "nested" / "settings.json").str();
};

DeviceInfo deviceNamed(const std::string& name, int id, int outputs, int inputs)
{
    auto device = DeviceInfo {};
    device.id = id;
    device.name = name;
    device.outputChannels = outputs;
    device.inputChannels = inputs;
    device.sampleRates = {44100, 48000};
    device.currentSampleRate = 44100;
    device.preferredSampleRate = 48000;
    return device;
}

auto tSettingsRoundTrip = test("Standalone/settingsRoundTripThroughAFile") = []
{
    auto file = TempFile {};

    auto settings = Settings {};
    settings.audio.output =
        StreamParameters(deviceNamed("Speakers", 3, 2, 0), false, 2, 0);
    settings.audio.sampleRate = 44100;
    settings.audio.maxBlockSize = 128;
    settings.midiInputPorts = {"Keys", "Pads"};
    settings.midiOutputPort = "Synth";
    settings.midiVirtualOutput = "My App";
    settings.pluginState = R"({"version":1,"params":{"Gain":-6}})";

    check(saveSettings(file.path, settings));

    auto loaded = loadSettings(file.path);

    check(loaded.has_value());
    check(loaded->version == 1);
    check(loaded->audio.output.has_value());
    check(loaded->audio.output->device.name == "Speakers");
    check(loaded->audio.output->nChannels == 2);
    check(!loaded->audio.input.has_value());
    check(loaded->audio.sampleRate == 44100);
    check(loaded->audio.maxBlockSize == 128);
    check(loaded->midiInputPorts == settings.midiInputPorts);
    check(loaded->midiOutputPort == "Synth");
    check(loaded->midiVirtualOutput == "My App");
    check(loaded->pluginState == settings.pluginState);
};

auto tSettingsNoVirtual =
    test("Standalone/settingsFromBeforeVirtualOutputsLoad") = []
{
    auto file = TempFile {};
    eacp::Files::writeFile(file.path, R"({"version":1,"midiOutputPort":"Synth"})");

    auto loaded = loadSettings(file.path);

    check(loaded.has_value());
    check(loaded->midiOutputPort == "Synth");
    check(loaded->midiVirtualOutput.empty());
};

auto tSettingsShellFields =
    test("Standalone/settingsRoundTripTheMuteWindowAppKeysAndGuard") = []
{
    auto file = TempFile {};

    auto settings = Settings {};
    settings.inputMuted = true;
    settings.window = WindowPosition {120.5f, -40.f};
    settings.app = {{"lastStateFile", "/Users/me/State.preset"}, {"empty", ""}};
    settings.audioOpenPending = true;

    check(saveSettings(file.path, settings));

    auto loaded = loadSettings(file.path);

    check(loaded.has_value());
    check(loaded->inputMuted);
    check(loaded->window == settings.window);
    check(loaded->app == settings.app);
    check(loaded->audioOpenPending);

    // No window saved is no window loaded, not one at the origin.
    settings.window.reset();
    check(saveSettings(file.path, settings));
    loaded = loadSettings(file.path);
    check(loaded.has_value());
    check(!loaded->window.has_value());
};

auto tSettingsNoShellFields =
    test("Standalone/settingsFromBeforeTheShellFieldsLoadAsDefaults") = []
{
    auto file = TempFile {};
    eacp::Files::writeFile(
        file.path,
        R"({"version":1,"midiInputPorts":["Keys"],"midiOutputPort":"Synth",)"
        R"("midiVirtualOutput":"","pluginState":"state"})");

    auto loaded = loadSettings(file.path);

    check(loaded.has_value());
    check(loaded->version == 1);
    check(loaded->midiInputPorts == Vector<std::string> {"Keys"});
    check(loaded->pluginState == "state");
    check(!loaded->inputMuted);
    check(!loaded->window.has_value());
    check(loaded->app.empty());
    check(!loaded->audioOpenPending);
};

auto tSettingsMissing = test("Standalone/settingsMissingOrGarbageAreNullopt") = []
{
    auto file = TempFile {};

    check(!loadSettings(file.path).has_value());

    eacp::Files::createDirectories(file.directory / "nested");

    auto write = [&](const std::string& text)
    { eacp::Files::writeFile(file.path, text); };

    write("");
    check(!loadSettings(file.path).has_value());

    write("  \n ");
    check(!loadSettings(file.path).has_value());

    write("not json {");
    check(!loadSettings(file.path).has_value());

    write("[1, 2]");
    check(!loadSettings(file.path).has_value());
};

auto tSettingsBackend = test("Standalone/settingsRoundTripTheAudioBackend") = []
{
    auto file = TempFile {};

    auto settings = Settings {};
    settings.audioBackend = Backend::DirectSound;
    check(saveSettings(file.path, settings));

    auto loaded = loadSettings(file.path);
    check(loaded.has_value());
    check(loaded->audioBackend == Backend::DirectSound);

    settings.audioBackend.reset();
    check(saveSettings(file.path, settings));

    loaded = loadSettings(file.path);
    check(loaded.has_value());
    check(!loaded->audioBackend.has_value());
};

auto tSettingsNoBackend =
    test("Standalone/settingsFromBeforeTheAudioBackendLoadAsNoPick") = []
{
    auto file = TempFile {};
    auto json = Miro::Json::getParsedValue(
        R"({"version":1,"midiOutputPort":"Synth","pluginState":"state",)"
        R"("audio":{"output":{"device":{"name":"Speakers","backend":"WinMM"},)"
        R"("nChannels":2},"sampleRate":48000,"maxBlockSize":128}})");
    eacp::Files::writeFile(file.path, Miro::Json::print(json, 2));

    auto loaded = loadSettings(file.path);

    check(loaded.has_value());
    check(!loaded->audioBackend.has_value());
    check(loaded->audio.output.has_value());
    check(loaded->audio.output->device.name == "Speakers");
    check(loaded->audio.maxBlockSize == 128);
    check(loaded->pluginState == "state");
};

// A file saveSettings wrote, every field set, pinned as text: what an earlier
// build left on disk, which this one must read as that build did, and which
// that build must read back once this one saved it.
// clang-format off
constexpr auto everyFieldFile = std::string_view {R"json({
  "app": {
    "lastStateFile": "/Users/me/State.preset"
  },
  "audio": {
    "input": {
      "device": {
        "backend": "Unknown",
        "currentSampleRate": 44100,
        "duplexChannels": 0,
        "id": 4,
        "inputChannels": 1,
        "isDefaultInput": false,
        "isDefaultOutput": false,
        "name": "Mic",
        "outputChannels": 0,
        "preferredSampleRate": 48000,
        "sampleRates": [
          44100,
          48000
        ]
      },
      "firstChannel": 0,
      "nChannels": 1
    },
    "maxBlockSize": 256,
    "options": null,
    "output": {
      "device": {
        "backend": "Unknown",
        "currentSampleRate": 44100,
        "duplexChannels": 0,
        "id": 3,
        "inputChannels": 0,
        "isDefaultInput": false,
        "isDefaultOutput": false,
        "name": "Speakers",
        "outputChannels": 2,
        "preferredSampleRate": 48000,
        "sampleRates": [
          44100,
          48000
        ]
      },
      "firstChannel": 0,
      "nChannels": 2
    },
    "sampleRate": 48000
  },
  "audioBackend": "WASAPI",
  "audioOpenPending": true,
  "inputMuted": true,
  "midiInputPorts": [
    "Keys",
    "Pads"
  ],
  "midiOutputPort": "Synth",
  "midiVirtualOutput": "My App",
  "pluginState": "{\"__bypass\":0,\"params\":{\"Gain\":-6.0},\"version\":1}",
  "version": 1,
  "window": {
    "x": 120.5,
    "y": -40
  }
})json"};
// clang-format on

auto tSettingsPinned =
    test("Standalone/settingsAnEarlierBuildSavedLoadAndSaveUnchanged") = []
{
    auto file = TempFile {};
    eacp::Files::writeFile(file.path, everyFieldFile);

    auto loaded = loadSettings(file.path);
    check(loaded.has_value());

    // Field for field what a whole read of the file makes of it.
    auto whole =
        Miro::createFromJSON<Settings>(Miro::Json::getParsedValue(everyFieldFile));
    check(Miro::toJSONString(*loaded, 2) == Miro::toJSONString(whole, 2));

    check(loaded->pluginState
          == R"({"__bypass":0,"params":{"Gain":-6.0},"version":1})");
    check(loaded->audio.output.has_value());
    check(loaded->audio.output->device.name == "Speakers");
    check(loaded->midiInputPorts == Vector<std::string> {"Keys", "Pads"});
    check(loaded->window == WindowPosition {120.5f, -40.f});

    // Saved again, it is the same bytes: same keys, same shape, so the build
    // that wrote it reads it back.
    check(saveSettings(file.path, *loaded));
    check(eacp::Files::readFile(file.path) == everyFieldFile);
};

auto tSettingsBadKey =
    test("Standalone/settingsAKeyThisBuildCannotReadCostsOnlyItsOwnField") = []
{
    auto file = TempFile {};
    auto good = Miro::toJSON(
        Miro::createFromJSON<Settings>(Miro::Json::getParsedValue(everyFieldFile)));

    // A value of another type or shape for each key, as a later build that
    // retyped or reshaped it would write.
    auto badValues = std::vector<std::pair<std::string, std::string>> {
        {"version", R"("two")"},
        {"audio", R"("Speakers")"},
        {"audio", R"([1, 2])"},
        {"audio", R"({"output": "Speakers"})"},
        {"audio", R"({"output": {"device": {"backend": "NoSuchApi"}}})"},
        {"audio", R"({"output": {"device": {"sampleRates": [{"rate": 1}]}}})"},
        {"audio", R"({"sampleRate": "fast", "maxBlockSize": {}})"},
        {"audioBackend", R"("NoSuchApi")"},
        {"audioBackend", R"({"name": "WASAPI"})"},
        {"midiInputPorts", R"("Keys")"},
        {"midiInputPorts", R"({"Keys": 1})"},
        {"midiOutputPort", R"({"name": "Synth"})"},
        {"midiVirtualOutput", R"(7)"},
        {"pluginState", R"({"params": {}})"},
        {"inputMuted", R"("yes")"},
        {"window", R"([1, 2])"},
        {"window", R"({"x": "left"})"},
        {"app", R"([1, 2])"},
        {"app", R"("lastStateFile")"},
        {"audioOpenPending", R"([1])"},
    };

    for (const auto& [key, bad]: badValues)
    {
        auto json = Miro::Json::getParsedValue(everyFieldFile);
        json.asObject()[key] = Miro::Json::getParsedValue(bad);
        eacp::Files::writeFile(file.path, Miro::Json::print(json, 2));

        auto loaded = loadSettings(file.path);
        check(loaded.has_value());

        if (!loaded)
            continue;

        // Every other field is as the file had it.
        auto read = Miro::toJSON(*loaded);

        for (const auto& [other, value]: good.asObject())
            if (other != key)
                check(read[other] == value);
    }
};

auto tSettingsLater =
    test("Standalone/settingsFromALaterBuildLoadWhatTheyShare") = []
{
    auto file = TempFile {};
    auto json = Miro::Json::getParsedValue(everyFieldFile);
    auto& object = json.asObject();
    object["midiClock"] = Miro::Json::getParsedValue(R"({"send": true})");
    object["audio"].asObject()["latencyCompensation"] = 12;
    object["window"].asObject()["display"] = "Studio";
    eacp::Files::writeFile(file.path, Miro::Json::print(json, 2));

    auto loaded = loadSettings(file.path);

    check(loaded.has_value());
    check(Miro::toJSONString(*loaded, 2) == everyFieldFile);
};

auto tSettingsPath = test("Standalone/settingsPathIsUnderTheVendorAndPlugin") = []
{
    auto path = settingsPath("Acme", "Gain");

    check(path.ends_with("Acme/Gain/settings.json"));
};

StreamConfig savedOutput(const DeviceInfo& device, int channels, int first)
{
    auto config = StreamConfig {};
    config.output = StreamParameters(device, false, channels, first);
    config.sampleRate = 48000;
    config.maxBlockSize = 256;
    return config;
}

StreamConfig fallbackConfig()
{
    auto config = StreamConfig {};
    config.output = StreamParameters(deviceNamed("Built-in", 1, 2, 0), false);
    config.sampleRate = 44100;
    config.maxBlockSize = 512;
    return config;
}

auto tResolveRepoint = test("Standalone/resolveConfigRepointsByName") = []
{
    auto earlier = deviceNamed("Interface", 9, 4, 2);
    auto devices = Vector<DeviceInfo> {deviceNamed("Built-in", 1, 2, 0),
                                       deviceNamed("Interface", 2, 4, 2)};

    auto resolved =
        resolveConfig(savedOutput(earlier, 2, 2), devices, fallbackConfig());

    check(resolved.output.has_value());
    check(resolved.output->device.id == 2);
    check(resolved.output->nChannels == 2);
    check(resolved.output->firstChannel == 2);
    check(!resolved.input.has_value());
    check(resolved.sampleRate == 48000);
    check(resolved.maxBlockSize == 256);
};

auto tResolveGone = test("Standalone/resolveConfigFallsBackForAMissingDevice") = []
{
    auto devices = Vector<DeviceInfo> {deviceNamed("Built-in", 1, 2, 0)};
    auto saved = savedOutput(deviceNamed("Gone", 4, 2, 0), 2, 0);
    saved.input = StreamParameters(deviceNamed("Gone Mic", 5, 0, 1), true);

    auto resolved = resolveConfig(saved, devices, fallbackConfig());

    check(resolved.output.has_value());
    check(resolved.output->device.name == "Built-in");
    check(!resolved.input.has_value());
    check(resolved.maxBlockSize == 256);
};

auto tResolveRate = test("Standalone/resolveConfigReplacesARateNotOffered") = []
{
    auto devices = Vector<DeviceInfo> {deviceNamed("Interface", 2, 4, 2)};
    auto saved = savedOutput(devices[0], 2, 0);
    saved.sampleRate = 96000;

    auto resolved = resolveConfig(saved, devices, fallbackConfig());

    check(resolved.sampleRate == 44100);
};

auto tResolveClamp = test("Standalone/resolveConfigClampsTheChannelSpan") = []
{
    auto devices = Vector<DeviceInfo> {deviceNamed("Interface", 2, 4, 2)};

    auto shifted = resolveConfig(savedOutput(devices[0], 2, 6), devices, {});
    check(shifted.output->nChannels == 2);
    check(shifted.output->firstChannel == 2);

    auto narrowed = resolveConfig(savedOutput(devices[0], 8, 0), devices, {});
    check(narrowed.output->nChannels == 4);
    check(narrowed.output->firstChannel == 0);
};

auto tResolveEmpty = test("Standalone/resolveConfigWithNoSideIsTheFallback") = []
{
    auto resolved = resolveConfig({}, {}, fallbackConfig());

    check(resolved.output.has_value());
    check(resolved.output->device.name == "Built-in");
    check(resolved.sampleRate == 44100);
    check(resolved.maxBlockSize == 512);
};

auto tResolvePorts = test("Standalone/resolvePortIdsMatchesByName") = []
{
    auto ports = Vector<MidiPortInfo> {{4, "Keys"}, {7, "Pads"}, {9, "Drums"}};
    auto ids = resolvePortIds({"Pads", "Gone", "Keys"}, ports);

    check(ids == Vector<int> {7, 4});
};

// StandaloneHost, never started unless a case says so, its settings in a
// temporary file.

GainPlugin& gainOf(StandaloneHost& host)
{
    return static_cast<GainPlugin&>(host.plugin());
}

auto tHostRoundTrip = test("Standalone/hostRestoresTheSessionItSaved") = []
{
    auto file = TempFile {};
    setCurrentPluginFormat(PluginFormat::Unknown);

    {
        auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
        check(host.settingsFile() == file.path);
        check(host.wrapper().plugin().format() == PluginFormat::Standalone);

        // The standalone is its own host.
        check(host.wrapper().plugin().hostName() == "Gain");
        check(currentPluginFormat() == PluginFormat::Standalone);

        gainOf(host).params.gain.setValue(-6.f);
        gainOf(host).params.width.setValue(0.9f);
    }

    auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};

    check(gainOf(host).params.gain.getValue() == -6.f);
    check(gainOf(host).params.width.getValue() == 0.9f);
};

auto tHostKeepsTheFile = test("Standalone/hostKeepsTheSavedStreamUntilStarted") = []
{
    auto file = TempFile {};

    auto settings = Settings {};
    settings.audio.output =
        StreamParameters(deviceNamed("Speakers", 3, 2, 0), false, 2, 0);
    settings.audio.maxBlockSize = 128;
    settings.midiInputPorts = {"Keys"};
    settings.midiOutputPort = "Synth";
    check(saveSettings(file.path, settings));

    {
        auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
        gainOf(host).params.gain.setValue(-12.f);
        host.saveSettings();
    }

    auto loaded = loadSettings(file.path);

    check(loaded.has_value());
    check(loaded->audio.output.has_value());
    check(loaded->audio.output->device.name == "Speakers");
    check(loaded->audio.maxBlockSize == 128);
    check(loaded->midiInputPorts == settings.midiInputPorts);
    check(loaded->midiOutputPort == "Synth");
    check(!loaded->pluginState.empty());
    check(loaded->pluginState != settings.pluginState);
};

auto tHostReset = test("Standalone/hostResetPluginRestoresTheDefaults") = []
{
    auto file = TempFile {};
    auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
    auto& params = gainOf(host).params;

    params.gain.setValue(-6.f);
    params.mode.setValue(2.f);
    params.width.setValue(0.9f);

    host.resetPlugin();

    check(params.gain.getValue() == 0.f);
    check(params.mode.getValue() == 0.f);

    // Session-only: a preset leaves it where it was.
    check(params.width.getValue() == 0.9f);

    // The reset was saved at once.
    auto loaded = loadSettings(file.path);
    check(loaded.has_value());
    check(!loaded->pluginState.empty());
};

auto tHostNoFile = test("Standalone/hostWithNoPathWritesNoFile") = []
{
    auto file = TempFile {};

    {
        auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), {}};
        check(host.settingsFile().empty());
        host.saveSettings();
        host.resetPlugin();
    }

    check(!eacp::Files::exists(file.directory));
};

auto tHostLayout = test("Standalone/hostReportsThePluginsLayout") = []
{
    auto effect = StandaloneHost {EA::makeOwned<GainPlugin>(), {}};
    check(effect.busLayout() == BusLayout::stereoInOut());
    check(!effect.hasMidiInput());
    check(!effect.hasMidiOutput());

    auto instrument = StandaloneHost {EA::makeOwned<SynthPlugin>(), {}};
    check(instrument.hasMidiInput());
    check(instrument.hasMidiOutput());
    check(instrument.injectMidi(MIDI::Event::noteOn(0, 60, 1.f)));
};

auto tHostIdentity = test("Standalone/hostAppliesTheDescriptionsIdentity") = []
{
    auto native = StandaloneHost {EA::makeOwned<GainPlugin>(), {}};
    check(native.plugin().parameters().identity() == ParameterIdentity {});

    auto juce = policyFor(IdScheme::JUCE, {.studioOneCompatibleParameters = false})
                    .parameters;
    auto port = StandaloneHost {EA::makeOwned<GainPlugin>(), {}, {}, juce};
    check(port.plugin().parameters().identity() == juce);
};

auto tHostStart = test("Standalone/hostStartsOnAGoneDeviceWithoutCrashing") = []
{
    auto file = TempFile {};

    auto settings = Settings {};
    settings.audio.output =
        StreamParameters(deviceNamed("No Such Device", 42, 2, 0), false);
    settings.audio.sampleRate = 48000;
    settings.audio.maxBlockSize = 256;
    settings.midiInputPorts = {"No Such Port"};
    settings.midiOutputPort = "No Such Port";
    check(saveSettings(file.path, settings));

    {
        auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
        host.start();

        // The gone device's side took the fallback's; there may be none.
        check(!host.config().output
              || host.config().output->device.name != "No Such Device");
        check(host.openMidiInputs().empty());
        check(!host.midiOutput());

        check(host.setMidiOutput(123456) != Error::NoError);
        check(!host.midiOutput());

        host.resetAudioAndMidi();
        check(host.openMidiInputs().empty());
    }

    // Started, so the file now holds what the host settled on.
    auto loaded = loadSettings(file.path);
    check(loaded.has_value());
    check(loaded->midiInputPorts.empty());
    check(loaded->midiOutputPort.empty());
    check(!loaded->audio.output
          || loaded->audio.output->device.name != "No Such Device");
};

// A host's virtual output, as another app on the machine subscribes to it: the
// input port of that name, in a MidiManager of its own.
bool subscribeTo(MidiManager& receiver,
                 const std::string& name,
                 std::atomic<int>& noteOns)
{
    for (auto attempt = 0; attempt < 50; ++attempt)
    {
        for (const auto& port: receiver.getInputPorts())
            if (port.name.find(name) != std::string::npos)
                return receiver.openInput(port.id,
                                          [&](const MidiMessage& message)
                                          {
                                              if (!message.bytes.empty()
                                                  && (message.bytes[0] & 0xF0)
                                                         == 0x90)
                                                  ++noteOns;
                                          })
                       == Error::NoError;

        eacp::Time::sleepMS(10);
    }

    return false;
}

auto tHostVirtualOut =
    test("Standalone/hostSendsThePluginsMidiOutThroughAVirtualOutput") = []
{
    auto name = loopbackName + " Virtual Out";
    auto host = StandaloneHost {EA::makeOwned<SynthPlugin>(), {}};

    // No virtual ports on this platform (Windows): the host has no output.
    if (host.setVirtualMidiOutput(name) != Error::NoError)
    {
        check(host.virtualMidiOutput().empty());
        check(!host.midi().isOutputOpen());
        return unavailable(noVirtualPorts);
    }

    check(host.virtualMidiOutput() == name);
    check(!host.midiOutput());
    check(host.midi().isOutputOpen());

    auto receiver = MidiManager {};
    auto noteOns = std::atomic<int> {0};

    if (!subscribeTo(receiver, name, noteOns))
        return unavailable(portNeverSeen);

    // The stream: the device's own when there is one, else blocks driven here.
    host.start();
    check(host.virtualMidiOutput() == name);

    auto stream = FakeStream {0, 2};

    if (!host.engine().isRunning())
        stream.run(host.engine(), true);

    host.injectMidi(MIDI::Event::noteOn(0, 67, 1.f));

    for (auto wait = 0; wait < 400 && noteOns == 0; ++wait)
    {
        if (!host.engine().isRunning())
            stream.run(host.engine());

        eacp::Time::sleepMS(5);
    }

    measured();
    check(noteOns == 1);

    // A picked port replaces it.
    check(host.setMidiOutput(std::nullopt) == Error::NoError);
    check(host.virtualMidiOutput().empty());
    check(!host.midi().isOutputOpen());

    receiver.closeAllInputs();
};

auto tHostVirtualSaved = test("Standalone/hostReopensTheVirtualOutputItSaved") = []
{
    auto file = TempFile {};
    auto name = loopbackName + " Saved Virtual Out";

    {
        auto host = StandaloneHost {EA::makeOwned<SynthPlugin>(), file.path};
        host.start();

        if (host.setVirtualMidiOutput(name) != Error::NoError)
            return unavailable(noVirtualPorts);
    }

    measured();

    auto loaded = loadSettings(file.path);
    check(loaded.has_value());
    check(loaded->midiVirtualOutput == name);
    check(loaded->midiOutputPort.empty());

    {
        auto host = StandaloneHost {EA::makeOwned<SynthPlugin>(), file.path};
        host.start();
        check(host.virtualMidiOutput() == name);
        check(host.midi().isOutputOpen());

        host.resetAudioAndMidi();
        check(host.virtualMidiOutput().empty());
        check(!host.midi().isOutputOpen());
    }

    loaded = loadSettings(file.path);
    check(loaded.has_value());
    check(loaded->midiVirtualOutput.empty());
};

// What a JUCE build of the plugin's standalone saved.

using JuceFixtures::FixturePlugin;

FixturePlugin& fixtureOf(StandaloneHost& host)
{
    return static_cast<FixturePlugin&>(host.plugin());
}

// A JUCE settings file beside the native one, holding `contents`.
std::string writeJuceSettings(const TempFile& file, const std::string& contents)
{
    auto path = file.directory / "Fixture.settings";
    eacp::Files::writeFile(path, contents);
    return path.str();
}

auto tJucePath = test("Standalone/juceSettingsPathIsNamedAfterTheJuceBuild") = []
{
    auto path = juceSettingsPath("Fixture");

    // The folder is the platform's; there may be none where JUCE knew none.
    check(path.empty() || path.ends_with("Fixture.settings"));
    check(juceSettingsPath("").empty());
};

// A port renamed since its JUCE build: name() is the new one, juce.pluginName
// the JucePlugin_Name the JUCE standalone saved under.
PluginDescription renamedPort(IdScheme scheme, std::string_view juceName)
{
    auto plugin = PluginDescription {};
    plugin.name = "Fixture Port";
    plugin.pluginCode = FourCC("Fxpt");
    plugin.idScheme = scheme;
    plugin.juce.pluginName = juceName;
    return plugin;
}

auto tJuceImportName =
    test("Standalone/aPortImportsFromItsJucePluginNamesSettings") = []
{
    auto port = renamedPort(IdScheme::JUCE, "Fixture");
    check(StandaloneHost::juceImportPath(port) == juceSettingsPath("Fixture"));

    // Without a JUCE name, the description's own; the legacy scheme is JUCE's too.
    auto unnamed = renamedPort(IdScheme::JUCELegacyIndex, {});
    check(StandaloneHost::juceImportPath(unnamed)
          == juceSettingsPath("Fixture Port"));

    // Where the platform has a JUCE folder, the two names are two files.
    if (!juceSettingsPath("Fixture").empty())
        check(StandaloneHost::juceImportPath(port)
              != StandaloneHost::juceImportPath(unnamed));
};

auto tJuceNativeScheme = test("Standalone/aNativeSchemeImportsNoJuceSettings") = []
{
    // The module constructor reads the user's real settings folders, so it is
    // not exercised here; this pins the path it imports from.
    auto native = renamedPort(IdScheme::Native, "Fixture");
    check(StandaloneHost::juceImportPath(native).empty());

    auto plug = renamedPort(IdScheme::TamberPlug, "Fixture");
    check(StandaloneHost::juceImportPath(plug).empty());
};

auto tJuceImport = test("Standalone/hostImportsAJuceBuildsSettingsOnce") = []
{
    auto file = TempFile {};
    auto juceFile = writeJuceSettings(
        file, JuceFixtures::standaloneSettings(JuceFixtures::apvtsBase64));

    {
        auto host =
            StandaloneHost {EA::makeOwned<FixturePlugin>(), file.path, juceFile};
        check(host.juceSettingsFile() == juceFile);

        auto& plugin = fixtureOf(host);
        check(plugin.legacyLoads == 1);
        check(plugin.origin == ForeignOrigin::JuceStandalone);
        check(plugin.context == StateContext::Session);
        check(JuceFixtures::holdsFixtureValues(plugin.params));
    }

    // The host's save wrote the native file, so the next launch reads that.
    auto loaded = loadSettings(file.path);
    check(loaded.has_value());
    check(loaded->pluginState.starts_with("{"));

    auto host = StandaloneHost {EA::makeOwned<FixturePlugin>(), file.path, juceFile};
    check(fixtureOf(host).legacyLoads == 0);
    check(JuceFixtures::holdsFixtureValues(fixtureOf(host).params));
};

auto tJuceNotNeeded = test("Standalone/aNativeSettingsFileWinsOverAJuceOne") = []
{
    auto file = TempFile {};

    {
        auto host = StandaloneHost {EA::makeOwned<FixturePlugin>(), file.path};
        fixtureOf(host).params.cutoff.setValue(2000.f);
    }

    auto juceFile = writeJuceSettings(
        file, JuceFixtures::standaloneSettings(JuceFixtures::apvtsBase64));
    auto host = StandaloneHost {EA::makeOwned<FixturePlugin>(), file.path, juceFile};
    check(fixtureOf(host).legacyLoads == 0);
    check(fixtureOf(host).params.cutoff.getValue() == 2000.f);
};

auto tJuceRefused =
    test("Standalone/aJuceImportThePluginCannotReadMovesNothing") = []
{
    auto file = TempFile {};

    // No such file, a file with no state, and a state the plugin refuses.
    {
        auto host = StandaloneHost {
            EA::makeOwned<FixturePlugin>(), {}, (file.directory / "Gone").str()};
        check(fixtureOf(host).legacyLoads == 0);
    }

    auto noState = writeJuceSettings(file, "<PROPERTIES/>");
    {
        auto host = StandaloneHost {EA::makeOwned<FixturePlugin>(), {}, noState};
        check(fixtureOf(host).legacyLoads == 0);
        check(JuceFixtures::holdsDefaults(fixtureOf(host).params));
    }

    // The blob's first 12 bytes: no XML the plugin can read.
    auto truncated = writeJuceSettings(
        file, JuceFixtures::standaloneSettings("12.VMjLgfS....O+fWarAhckI2bo8la"));
    auto host = StandaloneHost {EA::makeOwned<FixturePlugin>(), {}, truncated};
    check(fixtureOf(host).legacyLoads == 1);
    check(JuceFixtures::holdsDefaults(fixtureOf(host).params));
};

// What an app's shell keeps through the host: the input mute, the window, its
// own keys, the picked MIDI ports and the open guard.

Settings savedIn(const TempFile& file)
{
    auto loaded = loadSettings(file.path);
    check(loaded.has_value());
    return loaded.value_or(Settings {});
}

auto tHostShellFields = test("Standalone/hostKeepsTheMuteWindowAndAppKeys") = []
{
    auto file = TempFile {};
    auto position = WindowPosition {10.f, 20.5f};

    {
        auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
        check(!host.inputMuted());
        check(!host.windowPosition().has_value());
        check(!host.appSetting("lastStateFile").has_value());

        // Each one saved at once.
        host.setInputMuted(true);
        check(host.inputMuted());
        check(savedIn(file).inputMuted);

        host.setWindowPosition(position);
        check(host.windowPosition() == position);
        check(savedIn(file).window == position);

        host.setAppSetting("lastStateFile", "/Users/me/State.preset");
        host.setAppSetting("gone", "soon");
        host.setAppSetting("gone", std::nullopt);
        check(!host.appSetting("gone").has_value());

        auto expected = std::map<std::string, std::string> {
            {"lastStateFile", "/Users/me/State.preset"}};
        check(host.appSettings() == expected);
        check(savedIn(file).app == expected);
    }

    auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
    check(host.inputMuted());
    check(host.windowPosition() == position);
    check(host.appSetting("lastStateFile") == "/Users/me/State.preset");

    // A reset of the devices leaves what is not a device alone.
    host.start();
    host.resetAudioAndMidi();
    check(host.inputMuted());
    check(host.windowPosition() == position);
    check(host.appSetting("lastStateFile").has_value());

    host.setInputMuted(false);
    host.setWindowPosition(std::nullopt);
    check(!savedIn(file).inputMuted);
    check(!savedIn(file).window.has_value());
};

auto tHostShellFieldsUnstarted =
    test("Standalone/hostSavesItsOwnFieldsBeforeStartingWithTheFilesStream") = []
{
    auto file = TempFile {};

    auto settings = Settings {};
    settings.audio.output =
        StreamParameters(deviceNamed("Speakers", 3, 2, 0), false, 2, 0);
    settings.midiInputPorts = {"Keys"};
    check(saveSettings(file.path, settings));

    {
        auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
        host.setInputMuted(true);
        host.setWindowPosition(WindowPosition {1.f, 2.f});
        host.setAppSetting("key", "value");
    }

    auto loaded = savedIn(file);
    check(loaded.audio.output.has_value());
    check(loaded.audio.output && loaded.audio.output->device.name == "Speakers");
    check(loaded.midiInputPorts == settings.midiInputPorts);
    check(loaded.inputMuted);
    check(loaded.window == WindowPosition {1.f, 2.f});
    check(loaded.app.at("key") == "value");
};

// A plugin that reads the settings file when the stream prepares it, which is
// inside Engine::start(): what the file said while the open ran.
struct OpenWatcher : GainPlugin
{
    void prepare(const ProcessSpec& spec) override
    {
        GainPlugin::prepare(spec);

        auto loaded = loadSettings(path);
        auto expected = -1;
        firstPending.compare_exchange_strong(
            expected, loaded && loaded->audioOpenPending ? 1 : 0);
    }

    std::string path;
    std::atomic<int> firstPending {-1};
};

OpenWatcher& watcherOf(StandaloneHost& host)
{
    return static_cast<OpenWatcher&>(host.plugin());
}

OwningPointer<Plugin> watching(const TempFile& file)
{
    auto plugin = EA::makeOwned<OpenWatcher>();
    plugin->path = file.path;
    return plugin;
}

auto tHostGuard = test("Standalone/startMarksTheFileWhileItOpensTheSavedStream") = []
{
    auto file = TempFile {};

    auto settings = Settings {};
    settings.audio.output =
        StreamParameters(deviceNamed("Speakers", 3, 2, 0), false, 2, 0);
    check(saveSettings(file.path, settings));

    auto host = StandaloneHost {watching(file), file.path};
    check(!host.droppedAHungConfig());
    check(!savedIn(file).audioOpenPending);

    host.start();

    check(watcherOf(host).firstPending == 1);
    check(!savedIn(file).audioOpenPending);
};

auto tHostNoGuard = test("Standalone/startOnTheFallbackLeavesTheFileUnmarked") = []
{
    // A file with no stream in it: start() opens the fallback, unguarded.
    auto file = TempFile {};
    check(saveSettings(file.path, Settings {}));

    auto host = StandaloneHost {watching(file), file.path};
    host.start();

    check(watcherOf(host).firstPending == 0);
    check(!savedIn(file).audioOpenPending);
};

auto tHostHung = test("Standalone/aLaunchThatHungOpeningStartsOnTheFallback") = []
{
    auto file = TempFile {};

    {
        auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
        gainOf(host).params.gain.setValue(-6.f);
    }

    // What a launch that never came back from its open left behind.
    auto settings = savedIn(file);
    settings.audio.output =
        StreamParameters(deviceNamed("Speakers", 3, 2, 0), false, 2, 0);
    settings.audio.maxBlockSize = 128;
    settings.midiInputPorts = {"Keys"};
    settings.inputMuted = true;
    settings.audioOpenPending = true;
    check(saveSettings(file.path, settings));

    auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};

    // Only the stream is dropped.
    check(host.droppedAHungConfig());
    check(gainOf(host).params.gain.getValue() == -6.f);
    check(host.inputMuted());

    host.saveSettings();

    auto loaded = savedIn(file);
    check(!loaded.audio.output.has_value());
    check(!loaded.audio.input.has_value());
    check(!loaded.audioOpenPending);
    check(loaded.midiInputPorts == settings.midiInputPorts);

    host.start();

    const auto& fallback = host.fallbackConfig();
    check(host.config().output.has_value() == fallback.output.has_value());
    check(!host.config().output
          || host.config().output->device.name == fallback.output->device.name);
    check(!host.config().input.has_value());
};

auto tHostPicksKept = test("Standalone/hostKeepsPicksThatAreNotPluggedIn") = []
{
    auto file = TempFile {};

    auto settings = Settings {};
    settings.midiInputPorts = {"No Such Keys", "No Such Keys"};
    settings.midiOutputPort = "No Such Synth";
    check(saveSettings(file.path, settings));

    {
        auto host = StandaloneHost {EA::makeOwned<SynthPlugin>(), file.path};

        // Nothing to do before start().
        check(!host.poll());

        host.start();

        check(host.openMidiInputs().empty());
        check(!host.midiOutput());
        check(host.wantedMidiInputs() == settings.midiInputPorts);
        check(host.wantedMidiOutput() == "No Such Synth");
        check(!host.poll());
    }

    // Saved again by the destructor, picks and all.
    auto loaded = savedIn(file);
    check(loaded.midiInputPorts == settings.midiInputPorts);
    check(loaded.midiOutputPort == "No Such Synth");

    {
        auto host = StandaloneHost {EA::makeOwned<SynthPlugin>(), file.path};
        host.start();
        host.resetAudioAndMidi();
        check(host.wantedMidiInputs().empty());
        check(host.wantedMidiOutput().empty());
    }

    loaded = savedIn(file);
    check(loaded.midiInputPorts.empty());
    check(loaded.midiOutputPort.empty());
};

std::optional<MidiPortInfo> portNamed(const Vector<MidiPortInfo>& ports,
                                      const std::string& name)
{
    for (const auto& port: ports)
        if (port.name.find(name) != std::string::npos)
            return port;

    return std::nullopt;
}

// Up to two seconds for another client's port to come or go.
template <typename Done>
bool eventually(Done&& done)
{
    for (auto attempt = 0; attempt < 200; ++attempt)
    {
        if (done())
            return true;

        eacp::Time::sleepMS(10);
    }

    return false;
}

auto tHostReplugInput = test("Standalone/pollReopensAPickedInputPluggedBackIn") = []
{
    auto file = TempFile {};
    auto name = loopbackName + " Replugged Keys";

    // The controller: a port of another client's, plugged in by opening it.
    auto keyboard = MidiManager {};

    if (!keyboard.isAvailable()
        || keyboard.openVirtualOutput(name) != Error::NoError)
        return unavailable(noVirtualPorts);

    auto host = StandaloneHost {EA::makeOwned<SynthPlugin>(), file.path};
    host.start();

    auto port = std::optional<MidiPortInfo> {};
    auto inputs = [&] { return host.midi().getInputPorts(); };

    if (!eventually([&] { return (port = portNamed(inputs(), name)).has_value(); }))
        return unavailable(portNeverSeen);

    measured();

    check(host.setMidiInputOpen(port->id, true) == Error::NoError);
    check(host.wantedMidiInputs() == Vector<std::string> {port->name});
    check(!host.poll());

    // Unplugged: the open port goes, the pick stays and is saved.
    keyboard.closeOutput();
    check(eventually([&] { return !portNamed(inputs(), name).has_value(); }));

    check(host.poll());
    check(host.openMidiInputs().empty());
    check(host.wantedMidiInputs() == Vector<std::string> {port->name});

    host.saveSettings();
    check(savedIn(file).midiInputPorts == Vector<std::string> {port->name});

    // Plugged back in: the next poll opens it by name.
    check(keyboard.openVirtualOutput(name) == Error::NoError);
    check(eventually(
        [&]
        {
            host.poll();
            return !host.openMidiInputs().empty();
        }));

    auto reopened = portNamed(inputs(), name);
    check(reopened.has_value());
    check(reopened && host.midi().isInputOpen(reopened->id));
    check(!host.poll());

    // Closing it unpicks it.
    if (reopened)
        check(host.setMidiInputOpen(reopened->id, false) == Error::NoError);

    check(host.wantedMidiInputs().empty());
    check(savedIn(file).midiInputPorts.empty());

    keyboard.closeOutput();
};

auto tHostReplugOutput =
    test("Standalone/pollReopensAPickedOutputPluggedBackIn") = []
{
    auto name = loopbackName + " Replugged Synth";
    auto noteOns = std::atomic<int> {0};

    auto countNoteOns = [&](const MidiMessage& message)
    {
        if (!message.bytes.empty() && (message.bytes[0] & 0xF0) == 0x90)
            ++noteOns;
    };

    // The other app's input, which the host sends to.
    auto synth = MidiManager {};

    if (!synth.isAvailable() || !synth.openVirtualInput(name, countNoteOns))
        return unavailable(noVirtualPorts);

    auto host = StandaloneHost {EA::makeOwned<SynthPlugin>(), {}};
    host.start();

    auto port = std::optional<MidiPortInfo> {};
    auto outputs = [&] { return host.midi().getOutputPorts(); };

    if (!eventually([&] { return (port = portNamed(outputs(), name)).has_value(); }))
        return unavailable(portNeverSeen);

    measured();

    check(host.setMidiOutput(port->id) == Error::NoError);
    check(host.wantedMidiOutput() == port->name);
    check(!host.poll());

    synth.closeAllInputs();
    check(eventually([&] { return !portNamed(outputs(), name).has_value(); }));

    check(host.poll());
    check(!host.midiOutput());
    check(host.wantedMidiOutput() == port->name);

    check(synth.openVirtualInput(name, countNoteOns).has_value());
    check(eventually(
        [&]
        {
            host.poll();
            return host.midiOutput().has_value();
        }));

    // The plugin's MIDI out reaches the port plugged back in: on the device's
    // stream, or on blocks driven here where there is none.
    auto stream = FakeStream {0, 2};

    if (!host.engine().isRunning())
        stream.run(host.engine(), true);

    host.injectMidi(MIDI::Event::noteOn(0, 67, 1.f));

    for (auto wait = 0; wait < 400 && noteOns == 0; ++wait)
    {
        if (!host.engine().isRunning())
            stream.run(host.engine());

        eacp::Time::sleepMS(5);
    }

    check(noteOns == 1);

    check(host.setMidiOutput(std::nullopt) == Error::NoError);
    check(host.wantedMidiOutput().empty());

    synth.closeAllInputs();
};

// Which thread each prepare() ran on, and with what spec.
struct PrepareWatcher : GainPlugin
{
    void prepare(const ProcessSpec& spec) override
    {
        GainPlugin::prepare(spec);
        threads.push_back(eacp::Threads::currentThreadId());
        specs.push_back(spec);
    }

    std::vector<std::uint64_t> threads;
    std::vector<ProcessSpec> specs;
};

auto tHostRestart =
    test("Standalone/pollRestartsAMisShapedStreamOnTheMessageThread") = []
{
    auto host = StandaloneHost {EA::makeOwned<PrepareWatcher>(), {}};
    auto& plugin = static_cast<PrepareWatcher&>(host.plugin());

    // A config naming no device: the engine binds and prepares the plugin, but
    // no stream opens, so the blocks below are the only ones. Never start()ed,
    // as an app that only applies configs (Gestures) never is.
    auto config = StreamConfig {};
    config.sampleRate = sampleRate;
    config.maxBlockSize = blockSize;
    host.applyConfig(config);

    check(plugin.specs.size() == 1);
    check(plugin.specs[0].maxBlockSize == blockSize);
    check(!host.poll());

    // The device came back with periods twice the spec's, on its own thread.
    constexpr auto longer = blockSize * 2;
    auto channels = std::vector<std::vector<float>>(2, std::vector(longer, garbage));
    float* table[] = {channels[0].data(), channels[1].data()};

    auto info = AudioCallbackInfo {};
    info.numOutputs = 2;
    info.outputChannels = table;
    info.numSamples = longer;
    info.sampleRate = sampleRate;
    info.maxBlockSize = longer;
    info.dirty = true;

    auto audioThread = std::uint64_t {};
    auto audio = eacp::Threads::Thread(
        [&]
        {
            audioThread = eacp::Threads::currentThreadId();

            for (auto i = 0; i < 3; ++i)
            {
                host.engine().process(info);
                info.dirty = false;
            }
        });

    audio.join();

    check(plugin.specs.size() == 1);
    check(plugin.processed == 0);
    check(std::ranges::all_of(channels[0], [](float s) { return s == 0.f; }));

    // The app's timer: the restart prepares for what the device delivers.
    check(host.poll());

    check(plugin.specs.size() == 2);
    check(plugin.specs[1].maxBlockSize == longer);
    check(plugin.threads[1] == eacp::Threads::currentThreadId());
    check(std::ranges::none_of(plugin.threads,
                               [&](auto id) { return id == audioThread; }));
    check(!host.poll());

    // And the next block plays.
    host.engine().process(info);
    check(plugin.processed == 1);
};

// The audio driver. A machine may have one or none, so the switches go to Null,
// which opens anywhere, and to an API no test platform compiles in.

constexpr auto absentBackend = Backend::SndIO;

Error switchTo(StandaloneHost& host, Backend backend)
{
    host.devices().setBackend(backend);
    return host.applyConfig(host.devices().getDefaultOutputConfig());
}

auto tHostNoPickedBackend =
    test("Standalone/hostPicksNoBackendTheUserNeverChose") = []
{
    auto file = TempFile {};

    {
        auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
        host.start();
        host.applyConfig(host.config());
        check(!host.wantedBackend().has_value());
    }

    check(!savedIn(file).audioBackend.has_value());
};

auto tHostSavesBackend = test("Standalone/hostSavesTheBackendItSwitchedTo") = []
{
    auto file = TempFile {};
    auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
    host.start();
    auto automatic = host.devices().getBackend();

    check(switchTo(host, Backend::Null) == Error::NoError);
    check(host.devices().getBackend() == Backend::Null);
    check(host.engine().isRunning());
    check(host.wantedBackend() == Backend::Null);
    check(savedIn(file).audioBackend == Backend::Null);
    check(host.fallbackConfig().output.has_value());
    check(host.fallbackConfig().output->device.backend == Backend::Null);

    host.resetAudioAndMidi();
    check(host.devices().getBackend() == automatic);
    check(!host.wantedBackend().has_value());
    check(!savedIn(file).audioBackend.has_value());
};

auto tHostFailedSwitch =
    test("Standalone/hostGoesBackWhenTheBackendItSwitchedToFails") = []
{
    auto file = TempFile {};
    auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
    host.start();
    auto automatic = host.devices().getBackend();

    // Never picked, so going back to the default pins nothing.
    check(switchTo(host, absentBackend) != Error::NoError);
    check(host.devices().getBackend() == automatic);
    check(!savedIn(file).audioBackend.has_value());

    check(switchTo(host, Backend::Null) == Error::NoError);
    auto config = host.config();
    config.maxBlockSize = 256;
    check(host.applyConfig(config) == Error::NoError);

    check(switchTo(host, absentBackend) != Error::NoError);
    check(host.devices().getBackend() == Backend::Null);
    check(host.engine().isRunning());
    check(host.config().maxBlockSize == 256);
    check(host.config().output.has_value());
    check(host.wantedBackend() == Backend::Null);
    check(savedIn(file).audioBackend == Backend::Null);
};

auto tHostRestoresBackend = test("Standalone/hostRestoresEachBackendItSaved") = []
{
    for (auto backend: MakeASound::DeviceManager {}.getAvailableBackends())
    {
        auto file = TempFile {};
        auto settings = Settings {};
        settings.audioBackend = backend;
        check(saveSettings(file.path, settings));

        auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
        check(host.devices().getBackend() == backend);
        check(host.wantedBackend() == backend);

        // The default devices are the restored driver's.
        const auto& output = host.fallbackConfig().output;
        check(!output || output->device.backend == backend);

        host.saveSettings();
        check(savedIn(file).audioBackend == backend);
    }
};

auto tHostUnavailableBackend =
    test("Standalone/hostTakesTheDefaultForABackendThatIsNotAvailable") = []
{
    auto automatic = MakeASound::DeviceManager {}.getBackend();

    for (auto backend: {absentBackend, Backend::Null, Backend::Unknown})
    {
        auto file = TempFile {};
        auto settings = Settings {};
        settings.audioBackend = backend;
        check(saveSettings(file.path, settings));

        auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
        check(host.devices().getBackend() == automatic);
        check(!host.wantedBackend().has_value());

        host.saveSettings();
        check(!savedIn(file).audioBackend.has_value());
    }
};

auto tHostHungBackend =
    test("Standalone/aLaunchThatHungOpeningDropsTheBackendToo") = []
{
    auto backends = MakeASound::DeviceManager {}.getAvailableBackends();

    if (backends.empty())
        return;

    auto file = TempFile {};
    auto settings = Settings {};
    settings.audioBackend = backends[backends.size() - 1];
    settings.audioOpenPending = true;
    check(saveSettings(file.path, settings));

    auto host = StandaloneHost {EA::makeOwned<GainPlugin>(), file.path};
    check(host.droppedAHungConfig());
    check(!host.wantedBackend().has_value());
};

// ASIO, over scripted backends: no driver is loaded.

struct ASIOLaunch : FakeDevices::WithASIO
{
    explicit ASIOLaunch(const std::string& path)
        : host(EA::makeOwned<GainPlugin>(), path)
    {
        StandaloneHostTestAccess::replaceBackends(host, makeBackends());
    }

    Error open(const std::string& driver)
    {
        host.devices().setBackend(Backend::ASIO);
        auto config = StreamConfig {};
        config.sampleRate = 48000;

        for (auto& device: host.devices().getDevices())
            if (device.name == driver)
                config.output = StreamParameters {device, false};

        return host.applyConfig(config);
    }

    bool isOnDefault() const
    {
        return usual->running && !asio->running
               && host.engine().getConfig().output->device.backend
                      == Backend::WASAPI;
    }

    mutable StandaloneHost host;
};

Settings savedOnASIO(const std::string& driver)
{
    auto settings = Settings {};
    settings.audioBackend = Backend::ASIO;

    auto device = deviceNamed(driver, 7, 8, 8);
    device.backend = Backend::ASIO;
    settings.audio.output = StreamParameters {device, false, 2, 4};
    settings.audio.sampleRate = 48000;
    settings.audio.maxBlockSize = 96;
    return settings;
}

std::string errorsPrintedBy(const std::function<void()>& action)
{
    auto captured = std::ostringstream {};
    auto* previous = std::cerr.rdbuf(captured.rdbuf());
    action();
    std::cerr.rdbuf(previous);
    return captured.str();
}

bool mentions(const std::string& text, std::string_view wanted)
{
    return text.find(wanted) != std::string::npos;
}

auto tASIOCancel =test("Standalone/hostPutsTheStreamBackWhenNoASIODeviceIsPicked") =
    []
{
    auto file = TempFile {};
    auto launch = ASIOLaunch {file.path};
    auto& host = launch.host;
    host.start();

    auto config = host.config();
    config.maxBlockSize = 256;
    host.applyConfig(config);

    host.devices().setBackend(Backend::ASIO);
    host.poll();
    host.saveSettings();
    check(!savedIn(file).audioBackend.has_value());
    check(savedIn(file).audio.maxBlockSize == 256);

    host.cancelBackendSwitch();
    check(launch.isOnDefault());
    check(host.config().maxBlockSize == 256);
    check(launch.asio->numStarts == 0);

    auto starts = launch.usual->numStarts;
    host.cancelBackendSwitch();
    check(launch.usual->numStarts == starts);
};

auto tASIOReset = test("Standalone/hostResetNeverOpensAnASIODriver") = []
{
    auto file = TempFile {};
    auto launch = ASIOLaunch {file.path};
    launch.host.start();

    launch.host.devices().setBackend(Backend::ASIO);
    launch.host.resetAudioAndMidi();
    check(launch.isOnDefault());
    check(launch.asio->numStarts == 0);

    check(launch.open("Interface") == Error::NoError);
    check(!launch.host.fallbackConfig().output.has_value());

    auto starts = launch.asio->numStarts;
    launch.host.resetAudioAndMidi();
    check(launch.isOnDefault());
    check(launch.asio->numStarts == starts);
    check(!savedIn(file).audioBackend.has_value());
};

auto tASIORestores = test("Standalone/hostRestoresItsASIODriverByName") = []
{
    auto file = TempFile {};
    check(saveSettings(file.path, savedOnASIO("Interface")));

    auto launch = ASIOLaunch {file.path};
    launch.host.start();

    check(launch.asio->running);
    check(launch.asio->opened.output->device.id == 1);
    check(launch.asio->opened.output->firstChannel == 4);
    check(launch.asio->opened.output->nChannels == 2);
    check(launch.host.wantedBackend() == Backend::ASIO);
    check(savedIn(file).audio.output->firstChannel == 4);
};

auto tASIOGone = test("Standalone/hostPlaysOnTheDefaultWithoutItsASIODriver") = []
{
    auto nothingPicked = savedOnASIO("Interface");
    nothingPicked.audio = {};

    for (auto& settings: {savedOnASIO("Removed"), nothingPicked})
    {
        auto file = TempFile {};
        check(saveSettings(file.path, settings));

        auto launch = ASIOLaunch {file.path};
        auto errors = errorsPrintedBy([&] { launch.host.start(); });

        check(launch.isOnDefault());
        check(launch.asio->numStarts == 0);
        check(!launch.host.wantedBackend().has_value());
        check(!settings.audio.output || mentions(errors, "Removed"));
    }
};

auto tASIOFails = test("Standalone/hostNamesTheASIODriverThatDoesNotOpen") = []
{
    auto file = TempFile {};
    check(saveSettings(file.path, savedOnASIO("Interface")));

    auto launch = ASIOLaunch {file.path};
    launch.asio->startResult = Error::DRIVER_ERROR;
    auto errors = errorsPrintedBy([&] { launch.host.start(); });
    check(mentions(errors, "Could not open Interface: "));
    check(launch.isOnDefault());

    errors = errorsPrintedBy(
        [&] { check(launch.open("First Driver") == Error::DRIVER_ERROR); });
    check(mentions(errors, "Could not open First Driver: "));
    check(launch.isOnDefault());
    check(!savedIn(file).audioBackend.has_value());
};

auto tASIOSize = test("Standalone/hostKeepsTheSizeTheASIODriverRunsAt") = []
{
    auto file = TempFile {};
    auto launch = ASIOLaunch {file.path};
    auto& host = launch.host;
    host.start();
    check(launch.open("Interface") == Error::NoError);
    check(savedIn(file).audio.maxBlockSize == 96);

    // Set in the driver's control panel, past what the engine prepared for.
    launch.asio->blockSize = 1024;
    auto info = AudioCallbackInfo {};
    info.numSamples = 1024;
    info.maxBlockSize = 1024;
    info.sampleRate = 48000;
    host.engine().process(info);

    check(host.poll());
    check(launch.asio->opened.maxBlockSize == 1024);
    host.saveSettings();
    check(savedIn(file).audio.maxBlockSize == 1024);
};
} // namespace
} // namespace StandaloneTests
