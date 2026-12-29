// The validator library over the Audio Unit fixtures (Tests/HostFixtures, macOS):
// every core test passes on the effect and the instrument at strictness 10, and
// the bus tests see the effect's SupportedNumChannels.
//
// The validator loads through its FormatManager, and AUFormat would look the
// component up in the registry, which a test must never do for a fixture. So the
// manager here holds a format of the test's own in AU's place: it registers the
// fixture's factory out of its bundle (AudioComponentRegister) and loads the
// registered component directly, as the hosting suites do.

#include "ValidatorTestHelpers.h"

#include <MakeASound/Hosting/AU/HostedAudioUnit.h>
#include <MakeASound/Plugin/Core/Description.h>

#include <AudioToolbox/AudioToolbox.h>

#include <NanoTest/NanoTest.h>

#include <eacp/Core/Utils/FilePath.h>

#include <dlfcn.h>
#include <map>
#include <string>
#include <string_view>

#ifndef MAKEASOUND_HOST_FIXTURE_AU_DIR
#error "MAKEASOUND_HOST_FIXTURE_AU_DIR must name the fixtures' AU folder"
#endif

namespace ValidatorAUTests
{
using namespace nano;
using namespace MakeASound;
using namespace ValidatorTestHelpers;

namespace
{
struct Fixture
{
    const char* name;
    OSType type;
    FourCC code;

    // The folder holding its .component.
    const char* folder = MAKEASOUND_HOST_FIXTURE_AU_DIR;
};

// The fixture a description names, registered in this process on first use.
AudioComponent registeredComponent(const Fixture& fixture)
{
    static auto registered = std::map<std::string, AudioComponent> {};

    if (auto found = registered.find(fixture.name); found != registered.end())
        return found->second;

    auto binary = eacp::FilePath(fixture.folder)
                  / (std::string(fixture.name) + ".component") / "Contents" / "MacOS"
                  / fixture.name;
    auto* module = dlopen(binary.c_str(), RTLD_NOW | RTLD_LOCAL);
    auto* symbol =
        module != nullptr ? dlsym(module, "MakeASoundAUFactory") : nullptr;

    if (symbol == nullptr)
        return nullptr;

    auto description = AudioComponentDescription {
        .componentType = fixture.type,
        .componentSubType = fixture.code.toUint32(),
        .componentManufacturer = FourCC("MkTs").toUint32()};

    auto* component = AudioComponentRegister(
        &description,
        CFSTR("MakeASound Tests: Validator Fixture"),
        0x10000,
        reinterpret_cast<AudioComponentFactoryFunction>(symbol));

    registered[fixture.name] = component;
    return component;
}

const Fixture effectFixture {"HostFixtureEffect", kAudioUnitType_Effect, "HfEf"};
const Fixture instrumentFixture {
    "HostFixtureInstrument", kAudioUnitType_MusicDevice, "HfIn"};
const Fixture programsFixture {"HostFixturePrograms",
                               kAudioUnitType_Effect,
                               "HfPg",
                               MAKEASOUND_HOST_FIXTURE_PROGRAMS_DIR "/AU"};

const Fixture& fixtureNamed(std::string_view name)
{
    if (name == effectFixture.name)
        return effectFixture;

    if (name == programsFixture.name)
        return programsFixture;

    return instrumentFixture;
}

// Audio Units as the validator sees them, served from the registered fixtures
// only: a description's class id names the fixture.
struct RegisteredFixtureFormat : Hosting::HostFormat
{
    PluginFormat format() const override { return PluginFormat::AU; }

    Vector<std::string> defaultSearchFolders() const override { return {}; }

    Vector<std::string> findTargets(const Vector<std::string>&) const override
    {
        return {};
    }

    bool ownsTarget(std::string_view) const override { return false; }

    Hosting::ModuleScan scan(std::string_view) const override { return {}; }

    Hosting::LoadResult load(const Hosting::PluginDescription& description,
                             const Hosting::HostInfo& host) const override
    {
        const auto& fixture = fixtureNamed(description.name);
        auto* component = registeredComponent(fixture);

        if (component == nullptr)
            return {{}, "the fixture's factory could not be registered"};

        return Hosting::loadAudioUnit(component, description, host);
    }
};

struct FixtureFormats : Hosting::FormatManager
{
    FixtureFormats() { add(EA::makeOwned<RegisteredFixtureFormat>()); }
};

Hosting::PluginDescription describeFixture(const Fixture& fixture)
{
    auto description = Hosting::PluginDescription();
    description.format = PluginFormat::AU;
    description.classId =
        std::string(fixture.type == kAudioUnitType_Effect ? "aufx:" : "aumu:")
        + std::string(fixture.code.chars, 4) + ":MkTs";
    description.path = description.classId;
    description.name = fixture.name;
    description.vendor = "MakeASound Tests";

    if (fixture.type == kAudioUnitType_MusicDevice)
    {
        description.subCategories = "Instrument";
        description.hasMidiInput = true;
    }
    else
    {
        description.subCategories = "Fx";
    }

    return description;
}

bool mentions(const Validator::TestResult& result, std::string_view text)
{
    for (const auto& line: result.messages)
        if (line.find(text) != std::string::npos)
            return true;

    return false;
}
} // namespace

auto tEffect = test("ValidatorAU/everyCoreTestPassesOnTheAUEffect") = []
{
    const auto formats = FixtureFormats();
    checkAllPass(validate(formats, describeFixture(effectFixture)));
};

auto tInstrument = test("ValidatorAU/everyCoreTestPassesOnTheAUInstrument") = []
{
    const auto formats = FixtureFormats();
    checkAllPass(validate(formats, describeFixture(instrumentFixture)));
};

// The bus tests over the effect as an Audio Unit, whose answer is its
// SupportedNumChannels (main buses of one or two channels, in equal to out)
// and whose sidechain element can be neither reshaped nor switched off: its
// input lists mono and stereo for the main bus and mono (its one count) for
// the sidechain, disabling the sidechain is refused (a warning), and of the 13
// layouts it takes its own and the two with equal main buses and a mono
// sidechain.
auto tBuses = test("ValidatorAU/theBusTestsSeeTheMainBusCounts") = []
{
    const auto formats = FixtureFormats();
    const auto catalogue = Validator::coreTests();

    auto job = Validator::Job {.test = "Basic bus",
                               .plugin = describeFixture(effectFixture),
                               .options = strictOptions(),
                               .seed = 42};
    const auto basic = Validator::runJob(job, catalogue, formats);

    if (basic.status != Validator::Status::passed)
        printResult(basic);

    check(basic.status == Validator::Status::passed);
    check(mentions(basic, "\tNamed layouts: Mono, Stereo, Mono"));
    check(mentions(basic, "\tDiscrete layouts: Discrete #1, Discrete #2"));
    check(mentions(basic, "Main bus num output channels: 2"));
    check(mentions(basic, "!!! WARNING: Disabling non-main buses failed"));

    job.test = "Bus layout processing";
    const auto processing = Validator::runJob(job, catalogue, formats);

    if (processing.status != Validator::Status::passed)
        printResult(processing);

    check(processing.status == Validator::Status::passed);
    check(mentions(processing, "Layouts tested: 13, accepted by setBusesLayout: 3"));
};

// "Plugin programs" over the programs fixture as an Audio Unit: its factory
// presets are the programs, the present preset the starting one, put back at
// the end; and every core test passes on it.
auto tPrograms = test("ValidatorAU/pluginProgramsSelectsEachFactoryPreset") = []
{
    const auto formats = FixtureFormats();
    const auto catalogue = Validator::coreTests();

    auto job = Validator::Job {.test = "Plugin programs",
                               .plugin = describeFixture(programsFixture),
                               .options = strictOptions(),
                               .seed = 42};
    job.options.verbose = true;
    const auto result = Validator::runJob(job, catalogue, formats);

    if (result.status != Validator::Status::passed)
        printResult(result);

    check(result.status == Validator::Status::passed);
    check(mentions(result, "Num programs: 3"));
    check(mentions(result, "Program 1 name: Half"));
    check(mentions(result, "Changing program to: "));
    check(mentions(result, "Resetting program to: 0"));
    check(!mentions(result, "WARNING"));

    checkAllPass(validate(formats, describeFixture(programsFixture)));
};

} // namespace ValidatorAUTests
