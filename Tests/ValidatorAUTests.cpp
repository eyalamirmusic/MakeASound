// The validator library over the Audio Unit fixtures (Tests/HostFixtures, macOS):
// every core test passes on the effect and the instrument at strictness 10.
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

#include <dlfcn.h>
#include <filesystem>
#include <map>
#include <string>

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
};

// The fixture a description names, registered in this process on first use.
AudioComponent registeredComponent(const Fixture& fixture)
{
    static auto registered = std::map<std::string, AudioComponent> {};

    if (auto found = registered.find(fixture.name); found != registered.end())
        return found->second;

    auto binary = std::filesystem::path(MAKEASOUND_HOST_FIXTURE_AU_DIR)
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
        const auto& fixture = description.name == effectFixture.name
                                  ? effectFixture
                                  : instrumentFixture;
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

} // namespace ValidatorAUTests
