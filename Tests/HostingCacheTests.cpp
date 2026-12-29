// The scan cache: a database Tamber Plug wrote, read and written back unchanged;
// stamps and the blacklist; per-format eviction; the per-app default location;
// the search-box filter; and the module walk and stamp the cache keys on.

#include "HostingFixtures.h"
#include "TestFiles.h"

#include <MakeASound/Hosting/MakeASoundHosting.h>

#include <Miro/Reflection/Serialize.h>

#include <eacp/Core/Utils/FilePath.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/StdPath.h>

#include <NanoTest/NanoTest.h>

#include <filesystem>
#include <string>
#include <system_error>

namespace HostingCacheTests
{
using namespace nano;
using namespace MakeASound;
using namespace MakeASound::Hosting;

// The database's description, not the plugin core's, where a unity build sees
// both.
using MakeASound::Hosting::PluginDescription;

namespace
{
using eacp::FilePath;

FilePath freshFolder(const char* name)
{
    return TestFiles::freshFolder("MakeASoundHostingCacheTests", name);
}

// How the module walk spells what it finds: UTF-8 with '/' on every platform.
std::string walkText(const FilePath& path)
{
    return path.str();
}

// A bundle-shaped module with a binary of `bytes` bytes. The size is what a
// rewrite changes: mtimes have one-second granularity on some filesystems.
void makeBundle(const FilePath& path, std::size_t bytes = 64)
{
    eacp::Files::writeFile(path / "Contents" / "MacOS" / "binary",
                           std::string(bytes, 'x'));
}

void makeFile(const FilePath& path, std::size_t bytes = 8)
{
    eacp::Files::writeFile(path, std::string(bytes, 'x'));
}

PluginDescription
    makeDescription(std::string name, std::string path, std::string classId)
{
    auto description = PluginDescription();
    description.name = std::move(name);
    description.path = std::move(path);
    description.classId = std::move(classId);
    description.vendor = "MakeASound";
    description.version = "1.2.3";
    description.category = "Audio Module Class";
    description.subCategories = "Instrument|Synth";
    description.numAudioOutputs = 2;
    description.hasMidiInput = true;
    description.hasEditor = true;
    return description;
}

// A successful scan of the module at `path`, stamped from the real file.
ModuleScan makeScan(const std::string& path, const PluginDescription& description)
{
    auto scan = ModuleScan();
    scan.path = path;
    scan.setStamp(moduleStamp(path));
    scan.classes.add(description);
    return scan;
}

ModuleScan makeFailure(const std::string& path, bool crashed)
{
    auto scan = ModuleScan();
    scan.path = path;
    scan.setStamp(moduleStamp(path));
    scan.crashed = crashed;
    scan.error = crashed ? "the scan worker was killed" : "initialize failed";
    return scan;
}

PluginCacheDocument plugDocument()
{
    return Miro::createFromJSON<PluginCacheDocument>(
        Miro::Json::parse(std::string(HostingFixtures::pluginCacheDocument)));
}

auto tPlugReads = test("HostingCache/aDatabasePlugWroteLoadsUnchanged") = []
{
    const auto doc = plugDocument();

    check(doc.version == 1);
    check(doc.searchPaths.size() == 1);
    check(doc.modules.size() == 5);

    const auto& broken = doc.modules[0];
    check(broken.format == PluginFormat::VST3);
    check(broken.path.ends_with("/Broken.vst3"));
    check(broken.classes.empty());
    check(!broken.crashed);
    check(broken.error.find("Broken.vst3") != std::string::npos);
    check(broken.stamp() == ModuleStamp {1791931959, 5});

    const auto& gain = doc.modules[2];
    check(gain.succeeded());
    check(gain.classes.size() == 2);
    check(gain.classes[0].name == "Gain");
    check(gain.classes[0].classId == "4541504D4761696E5653543300000000");
    check(gain.classes[0].category == "Audio Module Class");
    check(gain.classes[0].numAudioInputs == 2);
    check(gain.classes[0].numAudioOutputs == 2);
    check(gain.classes[0].hasMidiInput);
    check(gain.classes[0].hasEditor);
    check(!gain.classes[0].isInstrument());
    check(gain.classes[1].name == "Not Gain");

    const auto& synth = doc.modules[1];
    check(synth.classes[0].subCategories == "Instrument|Synth");
    check(synth.classes[0].isInstrument());

    const auto& delay = doc.modules[4];
    check(delay.crashed);
    check(delay.classes.empty());
    check(delay.error == "the scan worker was killed after 1 ms");
    check(delay.stamp() == ModuleStamp {1791931959, 5185568});
};

auto tPlugBytes = test("HostingCache/aPlugDatabaseIsWrittenBackByteForByte") = []
{
    // The same keys, order, indent and number forms: a file written here is the
    // file Plug writes, so Plug reads it back.
    check(Miro::toJSONString(plugDocument(), 2)
          == HostingFixtures::pluginCacheDocument);
};

auto tPlugFile = test("HostingCache/aPlugDatabaseLoadsAndSavesThroughACache") = []
{
    const auto folder = freshFolder("plugFile");
    const auto path = folder / "Plugins.json";

    eacp::Files::writeFile(path, HostingFixtures::pluginCacheDocument);

    auto cache = PluginCache(path.str());
    check(cache.load());

    const auto plugins = cache.plugins();
    check(plugins.size() == 4);
    check(plugins[0].name == "Gain");
    check(plugins[1].name == "MidiTranspose");
    check(plugins[2].name == "Not Gain");
    check(plugins[3].name == "Synth");

    check(cache.save());

    const auto written = eacp::Files::readFile(path);
    check(written == HostingFixtures::pluginCacheDocument);

    eacp::Files::removeAll(folder);
};

auto tPlugAudioUnit = test("HostingCache/anAudioUnitEntryPlugWroteDecodes") = []
{
    const auto scan = Miro::createFromJSON<ModuleScan>(
        Miro::Json::parse(std::string(HostingFixtures::appleDelayScan)));

    check(scan.format == PluginFormat::AU);
    check(scan.path == "aufx:dely:appl");
    check(scan.stamp() == ModuleStamp {67072, 0});
    check(scan.classes.size() == 1);
    check(scan.classes[0].format == PluginFormat::AU);
    check(scan.classes[0].classId == "aufx:dely:appl");
    check(scan.classes[0].vendor == "Apple");
    check(scan.classes[0].name == "AUDelay");

    check(Miro::toJSONString(scan) == HostingFixtures::appleDelayScan);
};

auto tNoFormat = test("HostingCache/anEntryWithoutAFormatReadsAsVST3") = []
{
    const auto scan = Miro::createFromJSON<ModuleScan>(
        Miro::Json::parse(R"({"path":"/a/Old.vst3","classes":[]})"));

    check(scan.format == PluginFormat::VST3);
    check(scan.path == "/a/Old.vst3");
};

auto tRoundTrip = test("HostingCache/aCacheRoundTripsThroughItsFile") = []
{
    const auto folder = freshFolder("roundTrip");
    const auto module = (folder / "Fake.vst3").str();
    makeBundle(module, 128);

    const auto cachePath = (folder / "nested" / "Plugins.json").str();

    {
        auto cache = PluginCache(cachePath);
        cache.setSearchPaths({folder.str()});
        cache.apply(makeScan(module, makeDescription("Fake", module, "ABCD")));
        check(cache.save());
    }

    check(eacp::Files::exists(cachePath));

    auto reloaded = PluginCache(cachePath);
    check(reloaded.load());
    check(reloaded.searchPaths().size() == 1);
    check(reloaded.searchPaths()[0] == folder.str());

    const auto plugins = reloaded.plugins();
    check(plugins.size() == 1);
    check(plugins[0].name == "Fake");
    check(plugins[0].classId == "ABCD");
    check(plugins[0].isInstrument());
    check(reloaded.modulesNeedingScan({module}).empty());

    eacp::Files::removeAll(folder);
};

// A cache holds one entry per module (per pathKey, PathText.h). A file an older
// build wrote with a module twice loads with one entry for it, so the module
// is listed, found and evicted once, and the next save writes it once.
auto tDuplicates = test("HostingCache/aModuleListedTwiceInTheFileLoadsOnce") = []
{
    const auto folder = freshFolder("duplicates");
    const auto cachePath = (folder / "Plugins.json").str();
    const auto twice = walkText(folder / "Twice.vst3");
    const auto once = walkText(folder / "Once.vst3");

    {
        auto old = PluginCacheDocument();
        old.modules.add(makeScan(twice, makeDescription("Twice", twice, "T1")));
        old.modules.add(makeScan(once, makeDescription("Once", once, "O1")));
        old.modules.add(makeFailure(twice, false));
        old.modules.add(makeScan(twice, makeDescription("Twice", twice, "T2")));

        eacp::Files::writeFile(cachePath, Miro::toJSONString(old, 2));
    }

    auto cache = PluginCache(cachePath);
    check(cache.load());
    check(cache.document().modules.size() == 2);
    check(cache.plugins().size() == 2);

    const auto* entry = cache.find(twice);
    check(entry != nullptr && entry->succeeded());
    check(entry != nullptr && entry->classes[0].classId == "T1");
    check(!cache.isBlacklisted(twice));

    check(cache.save());

    auto reloaded = PluginCache(cachePath);
    check(reloaded.load());
    check(reloaded.document().modules.size() == 2);

    reloaded.removeMissing({once});
    check(reloaded.document().modules.size() == 1);
    check(reloaded.plugins().size() == 1);

    eacp::Files::removeAll(folder);
};

// Of a module's entries, the one that scanned survives, even when a failure came
// first: the old cache listed its classes, and the loaded one must too.
auto tDuplicateFailureFirst =
    test("HostingCache/aModuleListedTwiceKeepsTheEntryThatScanned") = []
{
    const auto folder = freshFolder("duplicateFailureFirst");
    const auto cachePath = (folder / "Plugins.json").str();
    const auto twice = walkText(folder / "Twice.vst3");
    const auto once = walkText(folder / "Once.vst3");

    {
        auto old = PluginCacheDocument();
        old.modules.add(makeFailure(twice, true));
        old.modules.add(makeScan(once, makeDescription("Once", once, "O1")));
        old.modules.add(makeScan(twice, makeDescription("Twice", twice, "T1")));
        old.modules.add(makeScan(twice, makeDescription("Twice", twice, "T2")));

        eacp::Files::writeFile(cachePath, Miro::toJSONString(old, 2));
    }

    auto cache = PluginCache(cachePath);
    check(cache.load());
    check(cache.document().modules.size() == 2);
    check(cache.plugins().size() == 2);

    // In the first entry's place, and the first that scanned.
    check(cache.document().modules[0].path == twice);
    check(cache.document().modules[0].succeeded());

    const auto* entry = cache.find(twice);
    check(entry != nullptr && entry->classes.size() == 1
          && entry->classes[0].classId == "T1");
    check(!cache.isBlacklisted(twice));

    eacp::Files::removeAll(folder);
};

auto tSorted = test("HostingCache/pluginsAreFlattenedAndSorted") = []
{
    const auto folder = freshFolder("sorted");
    const auto first = (folder / "A.vst3").str();
    const auto second = (folder / "B.vst3").str();
    makeBundle(first);
    makeBundle(second);

    auto cache = PluginCache((folder / "Plugins.json").str());

    auto twoClasses = makeScan(first, makeDescription("Zebra", first, "Z1"));
    twoClasses.classes.add(makeDescription("Alpha", first, "A1"));
    cache.apply(twoClasses);
    cache.apply(makeScan(second, makeDescription("Middle", second, "M1")));

    const auto plugins = cache.plugins();
    check(plugins.size() == 3);
    check(plugins[0].name == "Alpha");
    check(plugins[1].name == "Middle");
    check(plugins[2].name == "Zebra");

    eacp::Files::removeAll(folder);
};

auto tStale = test("HostingCache/onlyNewOrChangedModulesNeedScanning") = []
{
    const auto folder = freshFolder("stale");
    const auto known = (folder / "Known.vst3").str();
    const auto changed = (folder / "Changed.vst3").str();
    const auto fresh = (folder / "Fresh.vst3").str();
    makeBundle(known, 100);
    makeBundle(changed, 100);
    makeBundle(fresh, 100);

    auto cache = PluginCache((folder / "Plugins.json").str());
    cache.apply(makeScan(known, makeDescription("Known", known, "K1")));
    cache.apply(makeScan(changed, makeDescription("Changed", changed, "C1")));

    makeBundle(changed, 200);

    const auto needed = cache.modulesNeedingScan({known, changed, fresh});
    check(needed.size() == 2);
    check(needed.contains(changed));
    check(needed.contains(fresh));

    eacp::Files::removeAll(folder);
};

auto tBlacklist = test("HostingCache/aFailureIsBlacklistedUntilItsStampChanges") = []
{
    const auto folder = freshFolder("blacklist");
    const auto crashed = (folder / "Crash.vst3").str();
    const auto failed = (folder / "Fail.vst3").str();
    makeBundle(crashed, 64);
    makeBundle(failed, 64);

    auto cache = PluginCache((folder / "Plugins.json").str());
    cache.apply(makeFailure(crashed, true));
    cache.apply(makeFailure(failed, false));

    check(cache.isBlacklisted(crashed));
    check(cache.isBlacklisted(failed));
    check(cache.modulesNeedingScan({crashed, failed}).empty());
    check(cache.plugins().empty());

    // A new build of the plugin gets a second chance.
    makeBundle(crashed, 640);
    check(!cache.isBlacklisted(crashed));
    check(cache.modulesNeedingScan({crashed, failed}).size() == 1);

    eacp::Files::removeAll(folder);
};

auto tBlacklistReload = test("HostingCache/theBlacklistSurvivesASaveAndLoad") = []
{
    const auto folder = freshFolder("blacklistReload");
    const auto module = (folder / "Bad.vst3").str();
    const auto cachePath = (folder / "Plugins.json").str();
    makeBundle(module, 64);

    {
        auto cache = PluginCache(cachePath);
        cache.apply(makeFailure(module, false));
        check(cache.save());
    }

    auto reloaded = PluginCache(cachePath);
    check(reloaded.load());
    check(reloaded.isBlacklisted(module));

    const auto* entry = reloaded.find(module);
    check(entry != nullptr);
    check(entry->error == "initialize failed");

    eacp::Files::removeAll(folder);
};

auto tRemoveMissing = test("HostingCache/removeMissingDropsUninstalledModules") = []
{
    const auto folder = freshFolder("removeMissing");
    const auto kept = (folder / "Kept.vst3").str();
    const auto gone = (folder / "Gone.vst3").str();
    makeBundle(kept);
    makeBundle(gone);

    auto cache = PluginCache((folder / "Plugins.json").str());
    cache.apply(makeScan(kept, makeDescription("Kept", kept, "K1")));
    cache.apply(makeScan(gone, makeDescription("Gone", gone, "G1")));

    cache.removeMissing({kept});
    check(cache.plugins().size() == 1);
    check(cache.plugins()[0].name == "Kept");
    check(cache.find(gone) == nullptr);

    eacp::Files::removeAll(folder);
};

auto tRemoveByFormat = test("HostingCache/removeMissingByFormatSparesOthers") = []
{
    auto cache = PluginCache((freshFolder("removeByFormat") / "x.json").str());

    auto vst3 = ModuleScan();
    vst3.path = "/gone/Gone.vst3";

    auto audioUnit = ModuleScan();
    audioUnit.format = PluginFormat::AU;
    audioUnit.path = "aufx:dely:appl";

    cache.apply(vst3);
    cache.apply(audioUnit);

    // A VST3-only sweep found nothing: its own entry goes, the AU stays.
    cache.removeMissing({}, PluginFormat::VST3);
    check(cache.find("/gone/Gone.vst3") == nullptr);
    check(cache.find("aufx:dely:appl") != nullptr);

    cache.removeMissing({});
    check(cache.document().modules.empty());
};

auto tOnChanged = test("HostingCache/onChangedFiresOnlyForRealChanges") = []
{
    const auto folder = freshFolder("onChanged");
    const auto module = (folder / "Fake.vst3").str();
    makeBundle(module, 8);

    auto cache = PluginCache((folder / "Plugins.json").str());
    auto changes = 0;
    cache.onChanged = [&changes] { ++changes; };

    cache.setSearchPaths({folder.str()});
    check(changes == 1);

    cache.setSearchPaths({folder.str()});
    check(changes == 1);

    cache.apply(makeScan(module, makeDescription("Fake", module, "F1")));
    check(changes == 2);

    cache.removeMissing({module});
    check(changes == 2);

    cache.removeMissing({});
    check(changes == 3);

    eacp::Files::removeAll(folder);
};

auto tCorrupt = test("HostingCache/aCorruptFileReadsAsEmpty") = []
{
    const auto folder = freshFolder("corrupt");
    const auto cachePath = (folder / "Plugins.json").str();

    eacp::Files::writeFile(cachePath, R"({"version": 1, "modules": [ truncated)");

    auto cache = PluginCache(cachePath);
    check(!cache.load());
    check(cache.document().modules.empty());
    check(cache.document().searchPaths.empty());

    auto missing = PluginCache((folder / "Missing.json").str());
    check(!missing.load());
    check(missing.plugins().empty());

    eacp::Files::removeAll(folder);
};

auto tClear = test("HostingCache/clearRemovesTheFileAndTheDocument") = []
{
    const auto folder = freshFolder("clear");
    const auto cachePath = (folder / "Plugins.json").str();

    auto cache = PluginCache(cachePath);
    cache.setSearchPaths({folder.str()});
    cache.apply(makeFailure((folder / "A.vst3").str(), true));
    check(cache.save());

    auto changes = 0;
    cache.onChanged = [&changes] { ++changes; };

    check(cache.clear());
    check(!eacp::Files::exists(cachePath));
    check(cache.document().modules.empty());
    check(cache.searchPaths().empty());
    check(changes == 1);

    // Clearing a cache that was never saved still succeeds, quietly.
    check(cache.clear());
    check(changes == 1);

    eacp::Files::removeAll(folder);
};

auto tStampFunction = test("HostingCache/theStampFunctionDecidesStaleness") = []
{
    auto cache = PluginCache((freshFolder("stampFunction") / "x.json").str());

    auto audioUnit = ModuleScan();
    audioUnit.format = PluginFormat::AU;
    audioUnit.path = "aumu:Synt:Test";
    audioUnit.lastModified = 100;
    audioUnit.crashed = true;
    cache.apply(audioUnit);

    // By default an identifier stamps as a file that is not there: stale, and
    // never blacklisted.
    check(!cache.isBlacklisted(audioUnit.path));

    auto version = std::int64_t {100};
    cache.setStampFunction([&version](const ModuleScan&)
                           { return ModuleStamp {version, 0}; });

    check(cache.isBlacklisted(audioUnit.path));
    check(cache.modulesNeedingScan({audioUnit.path}).empty());

    version = 101;
    check(!cache.isBlacklisted(audioUnit.path));
    check(cache.modulesNeedingScan({audioUnit.path}).size() == 1);

    cache.setStampFunction({});
    check(!cache.isBlacklisted(audioUnit.path));
};

auto tDefaultPath = test("HostingCache/theDefaultDatabaseIsPerApp") = []
{
    const auto path = FilePath::fromNative(defaultPluginCachePath("My Host"));

    check(path.fileName() == "Plugins.json");
    check(path.parentDirectory().fileName() == "My Host");
    check(path.str().find("Tamber") == std::string::npos);

    const auto withCompany =
        FilePath::fromNative(defaultPluginCachePath("My Host", "Acme"));
    check(withCompany.parentDirectory().fileName() == "My Host");
    check(withCompany.parentDirectory().parentDirectory().fileName() == "Acme");

    check(FilePath::fromNative(defaultPluginCachePath()).fileName()
          == "Plugins.json");
};

PluginDescription filterable(std::string name,
                             std::string vendor,
                             std::string subCategories,
                             std::string path)
{
    auto description = PluginDescription();
    description.name = std::move(name);
    description.vendor = std::move(vendor);
    description.subCategories = std::move(subCategories);
    description.path = std::move(path);
    return description;
}

Vector<PluginDescription> filterList()
{
    return {
        filterable("Pigments", "Arturia", "Instrument|Synth", "/V/Pigments.vst3"),
        filterable("Pro-Q 3", "FabFilter", "Fx|EQ", "/V/FabFilter Pro-Q 3.vst3"),
        filterable("Mini V", "Arturia", "Instrument|Synth", "/V/Mini V.vst3"),
        filterable("Rev", "Arturia", "Fx|Reverb", "/V/Rev.vst3")};
}

auto tFilterBlank = test("HostingCache/aBlankFilterMatchesEverything") = []
{
    check(filterPlugins(filterList(), "").size() == 4);
    check(filterPlugins(filterList(), "   \t ").size() == 4);
};

auto tFilterFields = test("HostingCache/theFilterMatchesNameVendorKindOrPath") = []
{
    check(filterPlugins(filterList(), "pigments").size() == 1);
    check(filterPlugins(filterList(), "FABFILTER").size() == 1);
    check(filterPlugins(filterList(), "reverb").size() == 1);
    check(filterPlugins(filterList(), "mini v.vst3").size() == 1);
    check(filterPlugins(filterList(), "steinberg").empty());
    check(filterPlugins(filterList(), "/V/").size() == 4);
};

auto tFilterTokens = test("HostingCache/everyFilterTokenHasToMatchInOrder") = []
{
    const auto synths = filterPlugins(filterList(), "arturia   synth");

    check(synths.size() == 2);
    check(synths[0].name == "Pigments");
    check(synths[1].name == "Mini V");
    check(filterPlugins(filterList(), "arturia eq").empty());
};

auto tInstrument = test("HostingCache/instrumentIsACaseInsensitiveSubstring") = []
{
    check(filterable("", "", "Instrument|Synth", "").isInstrument());
    check(filterable("", "", "fx|instrument", "").isInstrument());
    check(!filterable("", "", "Fx|Delay", "").isInstrument());
};

auto tWalkDepth = test("HostingCache/theWalkFindsModulesAtAnyDepthButNotInside") = []
{
    const auto root = freshFolder("walkDepth");
    makeBundle(root / "Top.vst3");
    makeBundle(root / "Vendor" / "Deep" / "Nested.vst3");
    makeBundle(root / "Top.vst3" / "Contents" / "Helper.vst3");
    makeFile(root / "Bare.VST3");
    makeFile(root / "Readme.txt");

    const auto modules = findModulesWithExtension({root.str()}, ".vst3");

    check(modules.size() == 3);
    check(modules.contains(walkText(root / "Top.vst3")));
    check(modules.contains(walkText(root / "Vendor" / "Deep" / "Nested.vst3")));
    check(modules.contains(walkText(root / "Bare.VST3")));

    eacp::Files::removeAll(root);
};

auto tWalkPaths = test("HostingCache/theWalkTakesModulesAndSkipsMissingPaths") = []
{
    const auto root = freshFolder("walkPaths");
    const auto module = root / "Direct.vst3";
    makeBundle(module);

    const auto modules = findModulesWithExtension(
        {module.str(), root.str(), (root / "Missing").str(), ""}, ".vst3");

    // Found twice (named, and under its folder): reported once, sorted.
    check(modules.size() == 1);
    check(modules[0] == walkText(module));

    eacp::Files::removeAll(root);
};

auto tWalkSymlinks = test("HostingCache/theWalkFollowsSymlinksWithoutLooping") = []
{
    const auto root = freshFolder("walkSymlinks");
    makeBundle(root / "Real" / "Linked.vst3");

    // eacp makes no symlinks, so these stay on std::filesystem.
    auto ec = std::error_code();
    std::filesystem::create_directory_symlink(
        eacp::toStdPath(root / "Real"), eacp::toStdPath(root / "Link"), ec);
    std::filesystem::create_directory_symlink(
        eacp::toStdPath(root), eacp::toStdPath(root / "Real" / "Loop"), ec);

    if (ec)
        return;

    auto linked = 0;

    for (const auto& module: findModulesWithExtension({root.str()}, ".vst3"))
        if (module.ends_with("Linked.vst3"))
            ++linked;

    check(linked == 1);

    eacp::Files::removeAll(root);
};

auto tStamp = test("HostingCache/aBundleStampsFromItsBinary") = []
{
    const auto root = freshFolder("stamp");
    const auto bundle = root / "Stamped.vst3";
    makeBundle(bundle, 100);
    makeFile(bundle / "Contents" / "Resources" / "Samples.bin", 5000);

    const auto stamp = moduleStamp(bundle.str());
    check(stamp.fileSize == 100);
    check(stamp.lastModified != 0);

    makeBundle(bundle, 300);
    check(moduleStamp(bundle.str()).fileSize == 300);

    makeFile(root / "Plain.vst3", 42);
    check(moduleStamp((root / "Plain.vst3").str()).fileSize == 42);

    check(moduleStamp((root / "Missing.vst3").str()) == ModuleStamp());
    check(moduleStamp("") == ModuleStamp());

    eacp::Files::removeAll(root);
};

// A folder and a module named outside every ANSI code page: accented Latin,
// Hebrew and an emoji, as a user name or a vendor folder can be. Every path
// crosses into the filesystem through eacp, as UTF-8, so on Windows nothing
// may decode it in the ANSI code page or encode a found path back into it.
auto tNonAscii = test("HostingCache/aNonAsciiPathIsWalkedStampedAndCached") = []
{
    constexpr auto folderName = "Caf\xc3\xa9 \xd7\xa9\xd7\x9c \xf0\x9f\x8e\xb5";
    constexpr auto moduleName = "Synth\xc3\xa9.vst3";

    const auto base = freshFolder("nonAscii");
    const auto root = base / folderName;
    makeBundle(root / moduleName, 100);

    const auto rootText = root.str();
    const auto moduleText = rootText + "/" + moduleName;

    const auto modules = findModulesWithExtension({rootText}, ".vst3");
    check(modules.size() == 1);
    check(!modules.empty() && modules[0] == moduleText);

    check(moduleStamp(moduleText).fileSize == 100);

    const auto cachePath = rootText + "/Plugins.json";

    {
        auto cache = PluginCache(cachePath);
        cache.setSearchPaths({rootText});
        cache.apply(
            makeScan(moduleText, makeDescription("Accented", moduleText, "ACC1")));
        check(cache.save());
    }

    auto reloaded = PluginCache(cachePath);
    check(reloaded.load());
    check(reloaded.find(moduleText) != nullptr);
    check(reloaded.modulesNeedingScan({moduleText}).empty());
    check(reloaded.plugins().size() == 1);

    check(reloaded.clear());
    check(!eacp::Files::exists(root / "Plugins.json"));

    eacp::Files::removeAll(base);
};
} // namespace
} // namespace HostingCacheTests
