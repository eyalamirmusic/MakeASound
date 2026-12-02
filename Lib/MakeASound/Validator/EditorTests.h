#pragma once

#include "Test.h"

namespace MakeASound::Validator
{

// The editor tests, which coreTests() spreads through its catalogue. Each needs
// a GUI, so Options::skipGuiTests (--skip-gui-tests) leaves it out. They open
// editors through the run's EditorSupport (TestContext::hasEditor,
// showEditor); without one, as for a plugin with no editor, the ones that only
// open an editor pass having opened nothing, and Editor Automation and
// Background thread state run their parameter and state work with no editor
// open.
//
//   Editor                         2  the editor opened twice, cold and warm,
//                                     each expected
//   Open editor whilst processing  4  the editor opened while another thread
//                                     processes noise
//   Editor Automation              5  random values for every parameter from a
//                                     background thread, 100 times 10 ms apart
//                                     (1000 from 6), with the editor open
//   Editor stress                  6  the editor opened on a released plugin,
//                                     twice
//   Editor DPI Awareness           3  Windows only: the editor opened with the
//                                     thread's DPI awareness disabled
//   Background thread state        7  with the editor open, from a background
//                                     thread: the state saved, random values,
//                                     the state restored (on the message
//                                     thread for a VST3 or a CLAP plugin), and
//                                     2 s for the plugin's reaction
Test editorTest();
Test editorWhilstProcessingTest();
Test editorAutomationTest();
Test editorStressTest();
Test editorDpiAwarenessTest();
Test backgroundThreadStateTest();

} // namespace MakeASound::Validator
