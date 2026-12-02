#pragma once

#include "Options.h"
#include "../Hosting/PluginDescription.h"

#include <functional>
#include <string>
#include <string_view>

namespace MakeASound::Validator
{

class TestContext;

// Where a test's process calls run. The test body always runs on the message
// thread, where the hosting library wants nearly everything but process(), and
// a `background` test's TestContext::onAudioThread runs its blocks on a thread
// of their own while the message thread keeps pumping the event loop. (Editor
// Automation and Background thread state also make their parameter sets, and
// an Audio Unit's state calls, from a thread of their own, which the hosting
// library allows: see HostedPlugin.h.)
enum class TestThread
{
    message,
    background
};

// What a test adds to its description from a strictness up.
struct LevelNote
{
    int fromLevel = 1;
    std::string text;
};

// One validation test: its name and level, which a --disabled-tests list and a
// strictness select by, what it needs, and its body. Every member a
// catalogue entry may leave out has a default member initializer, `{}` included:
// gcc's -Wmissing-field-initializers flags a designated initializer that omits
// a member without one.
struct Test
{
    // What --disabled-tests lists name it by: never rename one.
    std::string name;

    // The lowest strictness it runs at, 1 to 10.
    int level = 1;

    TestThread thread = TestThread::message;

    // Opens an editor, so Options::skipGuiTests leaves it out.
    bool needsGui = false;

    // The formats it applies to; empty for every one.
    Vector<PluginFormat> formats {};

    std::string description {};
    Vector<LevelNote> levelNotes {};

    // Runs the test against TestContext's plugin, reporting through it. May
    // throw: the Runner reports that as an error.
    std::function<void(TestContext&)> run {};

    bool appliesTo(PluginFormat format) const;

    // The description, with what it checks at `strictness` appended.
    std::string describe(int strictness) const;
};

// The tests a tool runs, in the order it runs them unless told to shuffle.
// Assembled explicitly (coreTests() and whatever a tool adds), never by static
// registration, so what a binary runs is what it lists.
using Catalogue = Vector<Test>;

// The test named `name`, or null.
const Test* findTest(const Catalogue& catalogue, std::string_view name);

// Why `test` does not run for `plugin` under `options` (above the strictness,
// disabled, a GUI test while those are skipped, another format), or empty when
// it runs.
std::string reasonNotToRun(const Test& test,
                           const Hosting::PluginDescription& plugin,
                           const Options& options);

} // namespace MakeASound::Validator
