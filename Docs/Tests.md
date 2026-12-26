# Tests

Test layout and fixtures, moved verbatim from `CLAUDE.md`.

Suites are gated on which targets exist (see `Tests/CMakeLists.txt`). Allocation suites run only on Apple and Linux, because they need `dlsym(RTLD_NEXT)`. Shared fixtures:

- `Tests/TestPlugins.h`
- `Tests/JuceFixtures.h` (bytes written by JUCE 8.0.12)
- `Tests/TamberPlugFixtures.h` (ClassInfo written by Tamber Plug's AU, what Plug's AU and VST3 published, the ports)
- `Tests/JucePort.h` (with what JUCE 8.0.12's own builds of its twin published)
- `Tests/IdentityManifest.h` (`describeIdentity`, against `Tests/Identity/`)
- `Tests/*TestHost.h`, one per format
- `Tests/HostingFixtures.h` (a plugin database written by Tamber Plug's scanner), `Tests/HostingTestFormats.h` (stub formats), `Tests/FakeScanWorker.cpp` (a worker that misbehaves on request), `Tests/FakeValidateWorker.cpp` (the same for `Scheduler`'s validation workers, `Tests/SchedulerTests.cpp`) and `Tests/HostFixtures/` (VST3 fixture plugins, never installed, built into `<build>/HostFixtures`; `HostFixturePrograms`, also as AU and CLAP, has three programs; the `HostFixtureBroken*` ones fail one validator test each, and `BrokenExitCrash` passes them all and crashes the process at exit, which Stressor reports as a warning). Hosting tests use these and Apple's built-in AUs only, never a third-party plugin.

The per-format allocation suites' format-generic half lives in `Tests/*AllocationDriver.h` (VST3, AU, AUv3, AAX, Standalone, Hosting): the fixture suites call it, and so does `makeasound_add_allocation_tests(<plugin> [TEST_PREFIX <p>])` (`CMake/MakeASoundAllocationTests.cmake`, defined with `MakeASoundPlugin`, so a CPM consumer has it too), which builds `<plugin>-MakeASoundAllocationTests` from `Tests/PluginAllocations/` over every class of that plugin's `describeModule()`; `Tests/PluginAllocations/CMakeLists.txt` runs it over Gain, SynthPlugin, Visualizer and ConvolutionReverb. The AU, AUv3 and AAX test hosts get the plugin from the adapter, never from `TestPlugins::Module::lastCreated`.

`PluginTests.cpp` defines the tests' `describeModule()`.

Slow cases carry the CTest label `nightly`, from the name patterns in `makeasound_nightly_tests` at the top of `Tests/CMakeLists.txt`. CI's regular runs use `ctest -LE nightly`; the scheduled nightly run (and a manual run with `nightly` set) runs everything. Run them locally with `ctest --test-dir build -L nightly`.
