# Plan: MSValidator, a native plugin validator

Branches: each piece of work is a feature branch cut from `develop` with its pull
request into `develop`; `main` takes `develop` alone.

## Goal

Run every test pluginval runs, plus formats it does not (CLAP; AAX through
aaxval), faster (parallel child processes), with a fully native eacp UI. auval and
aaxval run alongside our own tests as jobs. A new tool, `Tools/MSValidator`, beside
`Tools/PluginValidator` (which keeps wrapping pluginval, auval and aaxval through
`MakeASoundPluginval`, unchanged).

## What we match: pluginval v2.0.0 (@286684f)

About 30 tests over strictness 1 to 10 (default 5, CI usually 10), under the same
names and levels, so a `--disabled-tests` list carries over. JUnit and JSON reports
in its schema: JUnit `<testsuites name=…>` with `classname="pluginval.validate"`
testcases; JSON `pluginval_version`, `command`, `target`, `start_time`,
`duration_ms`, `properties`, `summary {tests, passed, failed, errors}`, `tests
[{name, status, duration_ms, messages}]`.

## What we fix in it

It runs serially; all tests share one warm instance, so results depend on order;
its CLI validates in process, so a crash or timeout ends the run; it waits with
fixed sleeps; Automation's subnormal check calls `countInfs`; every test gets the
same random sequence (`UnitTest::getRandom` returns a copy); its noise is unseeded;
no double precision or offline processing; the larger-than-prepared block test
runs only for LV2/LADSPA; no CLAP or AAX.

## Architecture

- `MakeASoundValidator` (`Lib/MakeASound/Validator/`, alias
  `MakeASound::Validator`, over `MakeASoundHosting`): `Test {name, level, thread,
  needsGui, formats, run(TestContext&)}`; `TestContext` with a fresh instance per
  test, a seeded `Random` derived from (run seed, test name, repeat),
  `expect`/`log`, the deadline and the spec; `Runner` runs one job (test × plugin
  × seed × repeat) in this process into an event stream; a `Scheduler` takes jobs
  to a worker pool and aggregates; `Report` writes JUnit, pluginval JSON and a
  text log; `External/` wraps auval, aaxval and Steinberg's VST3 validator as
  jobs, reusing `MakeASoundPluginval`'s runners.
- `Tools/MSValidator`: one binary that is the GUI, the CLI and its own worker
  (`--makeasound-validate …`), the worker streaming `MAKEASOUND_VALIDATE:` JSON
  lines, so a crash keeps the partial log and is pinned on one test.
- A generic `WorkerPool` lifted out of `ScanCoordinator`. The scan protocol stays
  in `Apps/ScanProtocol` and the validation protocol in the tool: no worker
  protocol in `Lib/`.

## Run modes

A process per test (the default for now; reopened by the phase 1 benchmark, see
the open decisions), a process per plugin (the module loaded once, a fresh
instance per test), and in process (debugging). A per-plugin concurrency cap for
plugins that hate parallel instances.

## Performance

Jobs in parallel across plugins and tests; the external validators as concurrent
jobs (one aaxval `dsh` at a time); longest first, from recorded durations;
event-driven waits rather than sleeps; `--fail-fast` per plugin. Benchmarked
against pluginval 286684f on a few real plugins in phase 1 (below); the default
mode is still open.

## Hosting gaps to close (phase 2)

- A public release/unprepare (today a second `prepare()` is the closest) and
  `reset()` forwarding.
- Supported bus-layout enumeration (VST3 arrangements, AU channel info, CLAP
  audio-ports-config).
- Programs and presets (VST3 `IUnitInfo` program lists, AU factory presets, CLAP
  preset-load). MakeASound's own formats publish none either (the AUv3 answers an
  empty `factoryPresets`, the VST3 `'prst'` program id is reserved but unused), so
  Gain and Synth cannot exercise these tests until a plugin-side factory-preset
  API exists.
- Sample-accurate automation into hosted plugins. Every plugin format adapter
  already fills `ProcessContext::paramChanges` (VST3 queue points, AU v2
  `ScheduleParameter`, AUv3 parameter and ramp events, AAX at offset 0), and
  `PluginWrapper` applies it, but no `HostedPlugin` forwards it to the plugin it
  hosts (VST3 `inputParameterChanges`, AU `AudioUnitScheduleParameters`, CLAP
  param events). A block-splitting utility that walks the list would serve both
  a hosted plugin without ramps and a plugin's own process.
- SysEx is capped at `MIDI::SysEx::maxBytes` (32) through the hosting
  conversions: `VST3HostedPlugin` and `HostedAudioUnit` drop a longer dump the
  hosted plugin sends out, and nothing longer can be sent in. A "MIDI out well
  formed" test must not read a dropped dump as the plugin's fault. Lifting the
  cap means an out-of-line arena per `MIDI::Buffer` (inline payload kept, longer
  dumps in a preallocated byte arena) rather than a larger fixed cap, which would
  grow every event.

Beyond parity: double precision (`kSample64`, `process_64`) and offline
(`kOffline`, AU `OfflineRender`, `clap.render`).

## New tests beyond pluginval

Silence in, silence out after the tail; latency and tail consistency; MIDI out
well formed; double and offline; state into a second instance; two instances
processing at once; a block larger than prepared for every format where that is
legal; CLAP: `clap.thread-check` violations, activate/start_processing order, a
params flush while inactive, every plugin of a multi-plugin module; realtime
allocation checks through ScopedMemoryAllocations.

## UI (eacp only)

Tabs: Plugins (filter and table), Results (plugin × test grid with status,
duration and seed), Log (a ListBox). A strictness popup; an options menu (seed,
repeats, randomise, timeout, run mode, workers, realtime check); drag and drop;
"Copy repro command". eacp needs a progress bar and tree/grouped rows, contributed
to eacp, not this repo.

## Self-tests

Fixtures broken on purpose in `Tests/HostFixtures` (NaN out, allocates in process,
state not restored, a crash in a chosen test, a hang, a locale change): each test
must catch its bug and pass on the clean fixtures and on Gain and Synth, in CI on
all three platforms. Done: NaN out (`HostFixtureBrokenNaN`), allocates
(`HostFixtureBrokenAllocates`), state not restored (`HostFixtureBrokenState`,
with `HostFixtureDependentState` as its clean twin), discrete state not
restored (`HostFixtureBrokenDiscrete`), a crash (`HostFixtureBrokenCrash`), a
hang (`HostFixtureBrokenHang`), a locale change (`HostFixtureBrokenLocale`,
whose creation switches `LC_NUMERIC`) and NaN once a parameter moves
(`HostFixtureBrokenAutomation`, caught by "Automation" only).

## Build

`MAKEASOUND_BUILD_VALIDATOR`, ON by default only as the top-level project, apart
from the tests and `_BUILD_ALL`, skipped where `MakeASoundHosting` is not built.
ScopedMemoryAllocations: test-only except this library (and its tools), which
links `AllocationsChecker` `INTERFACE` so the interposers compile into the
executable. They are live only with `SCOPED_ALLOCATIONS_TEST` on Apple and Linux
(an API stub on Windows); `allocationChecking()` probes at run time and
"Allocations during process" reports skipped with the reason where nothing is
watching. A plugin's `new` is counted on macOS only while the executable exports
its operator new/delete, which `makeasound_enable_hosting`'s
`-no_exported_symbols` hides: the tool must export at least that family; a
plugin's direct `malloc` is never seen on macOS (two-level namespace), and always
on Linux.

## Phases

1. Foundation: the library, the test framework, reports, the core tests, the
   `WorkerPool`, the tool's CLI with workers, the benchmark.
   - Done (1a): `MAKEASOUND_BUILD_VALIDATOR`; `MakeASoundValidator` with
     `Options`, `Random`/`seedFor`, `Test`/`Catalogue`, `TestContext`,
     `Runner`/`planJobs`, `Event`/`ResultBuilder`, `Report` (JUnit, pluginval
     JSON, text) and `AllocationCheck`; the core tests "Open plugin (cold)",
     "Open plugin (warm)", "Plugin info", "Plugin state", "Automatable
     Parameters", "Audio processing", "Fuzz parameters", "Plugin state
     restoration" (byte-identical from 8) and "Allocations during process" (9);
     self-tests over the VST3, CLAP and AU fixtures and two broken fixtures
     (`HostFixtureBrokenNaN`, `HostFixtureBrokenAllocates`).
   - Done (1b): the `WorkerPool` (`Hosting/Workers/`, under `ScanCoordinator`
     now: N children, a per-group cap, per-job timeouts, stdout streamed line by
     line from `poll()`, `crashed`/`timedOut`/`notLaunched` told apart) and
     `Tools/MSValidator`: `MSValidatorCore` (the `Scheduler`, the worker
     protocol, the CLI, discovery and the external validators) under a thin
     `Main.cpp`, where the GUI will be a third branch. One binary is the CLI,
     its validation worker (`--makeasound-validate <base64 JSON | @file>`, a
     list of jobs, one flushed `MAKEASOUND_VALIDATE:` line per `Event`), its
     aaxval worker and its scan worker (Apps/ScanProtocol, so discovery's
     scans run plugin code out of process too). pluginval's CLI where it fits
     (`--strictness-level`, `--timeout-ms`, `--repeat`, `--randomise`,
     `--random-seed` hex or decimal, `--sample-rates`, `--block-sizes`,
     `--skip-gui-tests`, `--disabled-tests` file or list, `--verbose`,
     `--output-dir`, `--junit-xml`, `--json-results`, `--validate`) plus
     `--jobs`, `--run-mode per-test|per-plugin|in-process`, `--max-per-plugin`,
     `--fail-fast`, `--no-external`/`--external`, `--aax-tools`, and
     `list-tests`. The `Scheduler` folds each worker's events with
     `ResultBuilder`; a worker that dies pins an error on the test it had
     started (or its first), with how it died and its stderr tail, and in
     per-plugin mode the rest go on in a new worker; the scheduler's own
     watchdog kills a test past `--timeout-ms` plus 3 s of grace;
     `expectedDurationMs` is the hook for longest-first. auval runs as a job
     of its own (`/usr/bin/auval -strict` over a registered Audio Unit, never
     installing one), aaxval through the tool's aaxval worker over
     `MakeASoundPluginval::validateAAX`, one at a time; both report as tests
     named "auval" and "aaxval". The executable exports only the operator
     new/delete family (`makeasound_enable_hosting(... EXPORT_ALLOCATORS)`,
     `CMake/AllocatorExports.txt`), so "Allocations during process" is live in
     every run mode and catches `HostFixtureBrokenAllocates` through the tool.
     Fixtures `HostFixtureBrokenCrash` (a null write in process) and
     `HostFixtureBrokenHang` (process never returns); `MSValidatorToolTests`
     drive the binary.
   - Benchmark (MacBook M5 Max, 18 cores, Release; wall ms, the lower of two
     runs; pluginval 286684f with `--skip-gui-tests`; MSValidator
     `--no-external`; both with seed 0x2a, rates 44100, 48000, 96000 and
     blocks 64 to 1024; one plugin per run):

     | plugin (strictness) | pluginval | in-process | per-plugin 1 | per-test 1 | per-test 8 | per-plugin 8 |
     | --- | --- | --- | --- | --- | --- | --- |
     | Gain (5) | 797 | 83 | 164 | 417 | 232 | 167 |
     | Gain (10) | 795 | 84 | 165 | 599 | 297 | 166 |
     | Synth (5) | 1134 | 80 | 167 | 415 | 231 | 167 |
     | Synth (10) | 1454 | 96 | 167 | 598 | 299 | 164 |
     | Pro-Q 3 (5) | 1116 | 184 | 289 | 566 | 283 | 281 |
     | Pro-Q 3 (10) | 1892 | 270 | 346 | 832 | 382 | 348 |
     | Pro-C 2 (5) | 1011 | 200 | 299 | 598 | 283 | 303 |
     | Pro-C 2 (10) | 1037 | 249 | 337 | 828 | 382 | 335 |
     | Serum 2, two classes (5) | 3750 | 467 | 683 | 1549 | 550 | 465 |
     | Serum 2, two classes (10) | 23194 | 11412 | 11489 | 12947 | 5917 | 6505 |

     All five in one MSValidator run, 8 workers: 1015 (per-test) and 552
     (per-plugin) at 5, against 7808 for pluginval's five runs; 6673 and 6610
     at 10, against 28372. pluginval runs 16 tests per class at 5 and 24 at
     10 (with "auval" and "vst3 validator"), we run 6 and 9. The first run
     (pluginval 1.0.4) had our in-process Gain at 1428 ms at 10, almost all of
     it `onAudioThread` waiting on the event loop's ~25 ms tick; waking the
     loop when the audio work ends took "Audio processing" from 390 to 2 ms
     and "Fuzz parameters" from 830 to 1 ms. Our tests now take milliseconds,
     so a job is mostly its spawn and module load, about 55 ms ((per-test 1 -
     in-process) / jobs), 70 to 110 ms per per-plugin worker. Serum 2 at 10
     is "Plugin state restoration" (about 5 s per class: one `setState` per
     parameter, as pluginval does it), the critical path in every parallel
     mode. Verdicts: pluginval fails Pro-Q 3 and Pro-C 2 at 5 and 10 (its
     "vst3 validator": "Scan Programs", "Programlist 000 (id=0): No name"; on
     Pro-C 2 at 10 in one run of two) and at 10 also on "Discrete parameter
     state restoration" (Pro-Q 3 and Pro-C 2 "MIDI CC", Serum 2 "Bank"), so
     Serum 2 passes at 5 only; it passes Gain and Synth. MSValidator passes
     all five at both levels. Decision so far: per-test is the default run
     mode, with jobs = cores (clamped to 8), for its isolation; with the
     tests this fast, per-plugin now ties or beats it (552 against 1015 for
     the five at 5), so the default is open again (below).

   **Findings and open issues after phase 1.**

   Next (not started): every pluginval test no hosting gap blocks is done.
   Blocked: by the editor/GUI, the locale check's editor half, "Editor",
   "Editor DPI Awareness", "Open editor whilst processing", "Editor
   Automation", "Editor stress", "Background thread state"; by buses, "Basic
   bus" and "Bus layout processing"; by programs, "Plugin programs".

   - Done: "Discrete parameter state restoration" (8), pluginval's
     `DiscreteParameterStateTest`: per discrete parameter (`stepCount > 0`;
     automatable, not the bypass) a value in 0.1 to 0.9, the state saved and
     restored, the value read; a value 0.4 away, the same state restored, the
     read again equal within 0.0001. pluginval's sequence restarts, so the
     n-th discrete parameter takes "Plugin state"'s n-th draw, and on the
     shared instance a parameter the state does not hold keeps "Plugin
     state"'s value, which we replay. All three state tests set values
     unsnapped (`setUnsnapped`, JUCE's `setValue`). Fixture
     `HostFixtureBrokenDiscrete` (a load that writes a step only when it sees
     it change); fails it, passes the clean ones. Matches pluginval on all
     three plugins: Pro-Q 3 and Pro-C 2 fail on "MIDI CC", Serum 2 on "Bank".
   - Done: the replay caveat. "Plugin state"'s values are replayed only when
     pluginval would have run it before (`pluginvalRanBefore`: at this
     strictness, not in `--disabled-tests`).
   - Done: "vst3 validator", Steinberg's validator as an external job.
     `Tools/MSValidator/VST3Validator.cmake` CPM-fetches the vst3sdk umbrella
     at the vendored tag (v3.8.1_build_84) with only its `public.sdk`
     submodule, and builds `vst3validator` beside MSValidator over the
     vendored `vst3sdk-hosting` (its own executable, as pluginval builds it).
     pluginval's rules: VST3 only, strictness 5 and up, `-e` above 5, `-q`
     unless `--verbose`, passed iff it exits 0; once per class, as pluginval.
     `--external` takes `vst3validator`. Verdicts as pluginval's: Pro-Q 3
     fails ("Scan Programs": "Programlist 000 (id=0): No name"); Pro-C 2
     fails the same way in about one run of four, flaky inside Steinberg's
     validator itself; Serum 2, Gain and Synth pass.
   - Done: `WorkerPool::waitForActivity(timeoutMs)` blocks until a whole
     line, an exit (a thread per child waits on it), a timeout or stop grace
     coming due, a launchable job or `wake()`; the `Scheduler` run loop
     (also bounded by its own watchdog) waits on it, and `Discovery.cpp` on
     `ScanCoordinator::waitForActivity` over it, instead of a 2 ms sleep.
     A per-line cap
     (`setMaxLineBytes`, 8 MiB default; a longer line is cut, marked
     `workerTruncatedLineMarker`, counted in `truncatedLines`; a "\r" before
     the newline counts). A graceful `stop(id)` and `setStopGraceMs`
     (`Process::requestStop`, SIGTERM, then the kill; at once on Windows,
     which cannot signal a windowless child), `stopRequested` in the result.
   - Benchmark after these (MacBook, Release, strictness 10, externals on,
     seed 0x2a, `--jobs 8`; wall ms, two runs each; 11 tests per class):

     | plugin | per-test 8 | per-plugin 8 | slowest tests (ms) |
     | --- | --- | --- | --- |
     | Gain | 314, 295 | 170, 176 | vst3 validator 10 |
     | Synth | 401, 399 | 280, 278 | vst3 validator 170 |
     | Pro-Q 3 | 671, 677 | 508, 531 | vst3 validator 363 to 407 |
     | Pro-C 2 | 404, 376 | 350, 357 | vst3 validator 58 |
     | Serum 2, two classes | 6217, 6126 | 8013, 7976 | restoration 5.3 to 5.9 s, vst3 validator 3.5 s, discrete 1.3 to 1.6 s |

     All five in one run: 6613 (per-test), 8089 (per-plugin); per-plugin
     loses on Serum 2, whose three slow tests share a worker.

   - Done: `TestContext::onAudioThread` wakes the event loop when the audio
     work ends. `MessageThreadWait` (`Plugin/Realtime/MessageThread.h`) pumps
     the message loop until a condition holds and `wake()`, from any thread
     but the audio one, posts the stop that ends the pump at once, rather than
     at `runEventLoopUntil`'s next ~20 ms slice; a missed wake costs one
     slice, never the wait. About 1.3 s off every plugin's run at 10.
   - Done: "Plugin state" and "Plugin state restoration" match pluginval
     286684f exactly: non-bypass automatable parameters only; a VST3 state is
     both the component and the controller chunk, in JUCE's order; one
     synchronous `setState` of the saved state first, then per parameter a
     random value, a restore and the value back within 0.1; the state saved
     after must be byte-identical from strictness 8. JUCE's
     `UnitTest::getRandom` hands every test a copy of the same generator, so
     restoration sets the very values "Plugin state" set before it, which is
     why pluginval passes parameters a plugin does not persist (Pro-C 2 "MIDI
     CC"); we replay "Plugin state"'s values to match. Fixtures
     `HostFixtureDependentState` (a dependent parameter; passes) and
     `HostFixtureBrokenState` (its load swaps Low and High Cut; fails from
     8). Pro-Q 3, Pro-C 2 and Serum 2 now pass at 10 over four seeds. At 6 a
     load that ignores a parameter cannot be caught (only the bytes from 8
     do).
   - Done: the benchmark against pluginval 2.0.0 (286684f), above.
   - Done: "Automation" (3), "Parameters" (7) and "Parameter thread safety"
     (7), pluginval's (BasicTests.cpp), in `Validator/ParameterTests.{h,cpp}`.
     Automation follows pluginval's order: a prepare per rate and block size,
     a note channel and number drawn (a note only for an instrument),
     32-sample sub-blocks each after up to min(10, n) random values; no NaN
     or infinity in the block's output. From 6 subnormals fail it, where
     pluginval's check counts infinities (the fix in "What we fix"). Values
     reach the plugin through `setParameterFromAudioThread` at offset 0, as
     JUCE's hosted `setValue` from the test thread does; sample-accurate
     automation stays a hosting gap. Parameters reads every non-bypass
     automatable parameter's info and accessors and checks nothing, as
     pluginval. Parameter thread safety runs 500 rounds of values from the
     message thread (`callAsync`, its own copy of the sequence) while the
     audio thread sets every parameter and processes 500 blocks of 32 at
     44100 Hz, and checks nothing. It always overlaps the two threads, where
     pluginval's VST3 path finishes the message-thread loop before it
     prepares. Fixture `HostFixtureBrokenAutomation` (NaN once its Drive
     passes 0.5): Automation fails it, every other test passes it.
   - Done: "Non-releasing audio processing" (6), "Ensuring that the locale
     does not change during execution" (1, without the editor) and "Process
     called with a larger than prepared block size" (8), in
     `Validator/ProcessingTests.{h,cpp}`. Catalogue order as pluginval runs
     them: Non-releasing right after "Audio processing"; the parameter tests
     (BasicTests.cpp) then the locale test (LocaleTest.cpp) after "Discrete
     parameter state restoration"; the larger block test after "Allocations
     during process" (ExtremeTests.cpp). (Our "Automatable Parameters" and
     "Fuzz parameters" still sit earlier than pluginval runs them.)
     Non-releasing is pluginval's `runAudioProcessingTest(…, false)`: one
     prepare at the first spec, then a prepare per spec with no release, a
     note (channel, then number) drawn per spec, 10 blocks, and for an
     instrument a note on at min(10, block) and off in the last block,
     velocity 0.5. It skips a VST3 prepare at the spec the plugin already
     has, as JUCE's VST3 host does. There is no release to leave out (hosting
     gap): every `prepare()` already stops the plugin, as JUCE's does when
     called twice, so "Audio processing" (whose note details also differ
     from pluginval's) is this test without that skip. The larger block test
     logs pluginval's "INFO: Skipping test for plugin format" and passes for
     every format, CLAP included: `activate`'s `max_frames_count` bounds
     every block, as VST3, AU, AUv3 and AAX bound theirs. The locale check
     reads `setlocale(LC_ALL, nullptr)` after a load, a prepare and 4 blocks
     and compares it against the value just before its own load, then sets
     that one back; it still logs pluginval's startup (read at static init)
     and shutdown INFO lines, and a locale already changed before the load is
     an INFO, not a failure. pluginval compares against startup alone, which
     holds for its one plugin per process; here a process may load several, so
     `runJob` and MSValidator's in-process discovery set the C locale back
     after every job and scan (`Validator/Locale.h`, `ScopedLocaleRestore`),
     and one plugin's change no longer fails the next plugin's locale test
     nor turns the tool's own output into "3,5 s" (found on Linux in an
     in-process run of BrokenLocale beside Gain). A plugin that changes the
     locale once per process (at module load) is caught only where this
     test's load is the first, as per-test workers are. It needs no GUI, so
     it runs under `--skip-gui-tests`, which pluginval's does not; the editor
     half waits for the GUI tests. Fixture `HostFixtureBrokenLocale`: the
     locale test fails it, every other test passes it, in every run mode and
     beside a clean plugin in one process.
     Verdicts (MacBook, strictness 10, seed 0x2a): all six pass Gain, Synth,
     Pro-Q 3, Pro-C 2 and Serum 2, matching pluginval 286684f for the three
     processing tests and the locale check, and pluginval 1.0.4 for the
     three parameter tests (whose versions differ from 286684f only in the
     two-state value rule); pluginval 286684f fails `HostFixtureBrokenLocale`
     on the locale test with the same message.
     Also verified, before the locale fix above, on Windows (x64, MSVC
     14.52, Release, normal and unity trees: validator and tool suites 52/52
     three times, full ctest 1206/1208 with only the two known
     `HostingWorkerPool` "\r\n" failures; BrokenLocale switches to
     de_DE.UTF-8 under the UCRT; "Allocations during process" skipped as
     designed) and on Linux (gcc 16, Release, normal and unity: 55/55 three
     times, full ctest 1315/1315, all three run modes, the allocation check
     live). On Linux (Fedora aarch64, glibc 2.44) clean plugins keep `[C]` in
     all three run modes: nothing calls `setlocale` after static init. The
     only caller among the dependencies, GTK's `setlocale(LC_ALL, "")` in
     eacp's WebView (`gtk_init_check`), runs in eacp's separate
     `eacp-webkit-helper` process (`WebKitHelper-Linux.cpp`: "so GTK never
     enters the process that shows it"), never in a host; the WebView is
     also off by default here.
   - "Audio processing" does not match pluginval's note details (we send
     note 60 at offset 0, and notes also to effects with a MIDI input):
     bring it in line with Non-releasing's.
   - The AU path of Parameter thread safety schedules at most 256
     audio-thread parameter events per block
     (`HostedAudioUnit::scheduledCapacity`), so a plugin with more
     parameters silently drops the rest each block.
   - The benchmark paragraphs' test counts ("we run 6 and 9", "11 tests per
     class") predate the six tests above; `list-tests` now gives 8 core
     tests per class at 5 and 16 at 10, 9 and 17 for a VST3 with "vst3
     validator" (pluginval: 16 and 24).
   - Open decision: an optional mode stricter than pluginval for state
     restoration, with fresh random values and non-persisted automatable
     parameters flagged rather than passed by the shared sequence.
   - Open decision: the state tests set unsnapped values (between steps),
     as JUCE's hosted `setValue` does; kept for parity, though a host
     would snap them.
   - Open decision: the vst3 validator runs once per class (Serum 2's two
     classes cost 3.5 s each over the same module); `-cid` would test one
     class per run. Kept per class, as pluginval.
   - Open decision: the default run mode. With the tests in milliseconds,
     per-plugin ties or beats per-test in every row but Serum 2 at 10;
     per-test keeps the crash isolation.
   - A worker that finishes all its tests and then crashes at exit is
     ignored: report it as a warning on that plugin, not a test failure.
   - `MSValidatorCore`'s scheduler and CLI are tested only through the built
     binary: add direct `Scheduler` unit tests (phase 3).
   - Verified on Windows (x64 MSVC, Release; tests in the desktop session)
     and Linux (Fedora aarch64, gcc, Release): everything builds, the
     `vst3validator` target included, and the whole ctest passes twice
     (Linux 1146 of 1146; Windows 1062 of 1064), the WorkerPool, scan and
     tool suites five more times each; MSValidator at 10 passes Gain and
     Synth on both, "vst3 validator" and "Discrete parameter state
     restoration" included, "Allocations during process" skipped on
     Windows as designed. The two Windows failures are older than this
     work: `HostingWorkerPool/linesStreamBeforeTheJobEnds` and
     `aCrashKeepsWhatTheJobWrote` expect the fake worker's exact bytes, but
     its text-mode stdout writes "\r\n" for "\n" there (and "\r\r\n" for
     "\r\n"). Still unverified: Windows crash classification (NTSTATUS;
     `abort()` reads as exit 3) and `killDescendants` through job objects
     beyond the suites; third-party plugins off macOS. aaxval has never run
     (no AAX tools here; never in CI).
   - `WorkerPool` gaps left: eacp's `Process` still buffers a child's whole
     output (`WorkerResult::output`), so the line cap bounds only the line
     buffer; per-group caps and priorities (one shared cap today); POSIX
     `killDescendants` misses descendants that change process group;
     `Apps/PluginScanner` still polls with a 5 ms sleep; nothing sets a stop
     grace yet (the `Scheduler` kills at once).
   - auval sees only installed or registered components, so it cannot
     validate the AU test fixture without installing it; the tool tests use
     Apple's `aufx:dely:appl` instead.
   - Longest-first scheduling from recorded per-test durations
     (`expectedDurationMs` is the hook).
2. The hosting gaps above.
3. Full parity: buses, programs, editor tests, thread safety, the external
   validators as jobs, the remaining broken fixtures.
4. The eacp UI.
5. Beyond pluginval: the CLAP-specific tests, double and offline, realtime.
6. CI adoption, next to pluginval until the results agree.
