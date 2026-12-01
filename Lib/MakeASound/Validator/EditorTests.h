#pragma once

#include "Test.h"

namespace MakeASound::Validator
{

// pluginval's editor tests (BasicTests.cpp and EditorTests.cpp at 286684f),
// under its names and levels, which coreTests() puts where pluginval's order
// has them. Each needs a GUI, so Options::skipGuiTests leaves it out, as
// pluginval's --skip-gui-tests does. They open editors through the run's
// EditorSupport (TestContext::hasEditor, showEditor); without one, as for a
// plugin with no editor, the ones that only open an editor pass having opened
// nothing, and Editor Automation and Background thread state run their
// parameter and state work with no editor open, as pluginval's do.
//
//   Editor                         2  the editor opened twice, cold and warm,
//                                     each expected
//   Open editor whilst processing  4  the editor opened while another thread
//                                     processes noise
//   Editor Automation              5  random values for every parameter, 100
//                                     times 10 ms apart (1000 from 6), with
//                                     the editor open
//   Editor stress                  6  the editor opened on a released plugin,
//                                     twice
//   Editor DPI Awareness           3  Windows only: the editor opened with the
//                                     thread's DPI awareness disabled
//   Background thread state        7  with the editor open: the state saved,
//                                     random values, the state restored, and
//                                     2 s for the plugin's reaction
Test editorTest();
Test editorWhilstProcessingTest();
Test editorAutomationTest();
Test editorStressTest();
Test editorDpiAwarenessTest();
Test backgroundThreadStateTest();

} // namespace MakeASound::Validator
