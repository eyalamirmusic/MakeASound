# Plan: Stressor, a native plugin validator

Branches: each piece of work is a feature branch cut from `develop` with its pull
request into `develop`; `main` takes `develop` alone.

## Goal

A native plugin validator for every format MakeASound hosts (VST3, AU, CLAP),
fast (parallel child processes), with a fully native eacp UI. auval runs
alongside our own tests as a job. Validating AAX bundles is out of scope for now
(the aaxval job was removed; see phase 5). The tool is
`Tools/Stressor`, over the `MakeASoundValidator` library, and CI runs it on
every desktop lane.

## Tests and reports

About 30 tests over strictness 1 to 10 (Stressor's default is 10;
`Validator::Options`' own default is 5), each with a name and a level, selected
by `--tests` and left out by `--disabled-tests`. JUnit and JSON reports: JUnit
`<testsuites name=…>` with `classname="stressor.validate"` testcases; JSON
(`Validator::toJsonReport`) `stressor_version`, `command`, `target`,
`start_time`, `duration_ms`, `properties`, `summary {tests, passed, failed,
errors}`, `tests [{name, status, duration_ms, messages}]`.

## Design

Tests run in parallel; every test gets a fresh instance, so results do not
depend on order; validation runs out of process, so a crash or timeout is pinned
on one test and the run goes on; waits are event-driven, never fixed sleeps;
Automation's subnormal check counts subnormals; every test gets its own seeded
random sequence, derived from the run seed, its name and the repeat, and its
noise is seeded too; CLAP is covered.

## Architecture

- `MakeASoundValidator` (`Lib/MakeASound/Validator/`, alias
  `MakeASound::Validator`, over `MakeASoundHosting`): `Test {name, level, thread,
  needsGui, formats, run(TestContext&)}`; `TestContext` with a fresh instance per
  test, a seeded `Random` derived from (run seed, test name, repeat),
  `expect`/`log`, the deadline and the spec; `Runner` runs one job (test × plugin
  × seed × repeat) in this process into an event stream; a `Scheduler` takes jobs
  to a worker pool and aggregates; `Report` writes JUnit, JSON
  (`toJsonReport`) and a text log.
- `Tools/Stressor`: one binary that is the GUI, the CLI and its own worker
  (`--makeasound-validate …`), the worker streaming `MAKEASOUND_VALIDATE:` JSON
  lines, so a crash keeps the partial log and is pinned on one test; on macOS
  an app bundle with `LSUIElement`, so neither it nor a worker shows in the
  Dock. auval (`Source/External-macOS.cpp`) runs as a job, and so does
  Steinberg's VST3 validator, only when asked for (`--external vst3validator`)
  and only in a build with `MAKEASOUND_BUILD_VST3_VALIDATOR`, linked into
  Stressor and run in a worker of its own (`--makeasound-vst3validator …`),
  never in the main process (aaxval was a job too, until removed at the user's
  request).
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
jobs; longest first, from recorded durations;
event-driven waits rather than sleeps; `--fail-fast` per plugin. The run modes
were benchmarked on a few real plugins in phase 1 (below); the default mode is
still open.

## Hosting gaps to close (phase 2)

- Done (see phase 2 below): a public release/unprepare and `reset()`
  forwarding.
- Done (see phase 2 below): supported bus-layout enumeration (VST3
  arrangements, AU channel info, CLAP audio-ports-config and
  configurable-audio-ports).
- Done (see phase 2 below): programs and presets (VST3 `IUnitInfo` program
  lists, AU factory presets, CLAP preset-discovery and preset-load), with a
  plugin-side program API that MakeASound's VST3, AU and CLAP formats publish.
- Done (see phase 2 below): SysEx of any length through the hosting
  conversions and the plugin adapters (an out-of-line arena per
  `MIDI::Buffer`).
- Done (see phase 2 below): sample-accurate automation into hosted plugins
  (VST3 `inputParameterChanges`, AU `AudioUnitScheduleParameters`, CLAP param
  events), with the block-splitting walks in `ParameterChanges`.

## UI (eacp only)

- One binary: `Stressor gui`, or `Stressor` with no arguments, opens the
  window (with no arguments only where a window can show: under EACP_HEADLESS,
  on Linux with no display, in Windows' session 0 or in a build without eacp's
  UI it stays the CLI's "nothing to validate", exit 2, while `gui` says why no
  window can show and exits 1); the same binary stays the CLI
  and its own scan and validation worker. On macOS it is an `LSUIElement` CLI, so
  the GUI mode calls `setDockIconVisible(true)`. Windows console handling is part
  of the scaffold (R3).
- One plugin per validation; the GUI never runs a multi-plugin grid. The plugin
  comes from a scan (out of process, the app's own binary as the scan worker),
  picked from the filterable list of scanned plugins; from a plugin file or
  bundle opened through a file picker or dropped on the window; or from the
  command line (`Stressor gui <path>`).
- The main view lists validation runs, in progress and finished, one plugin
  each: its tests live as they run (status, duration, seed, messages), a
  progress bar and Stop. Finished runs stay listed so their results can be
  reread. A run's log is shown with it.
- Controls: a strictness popup; an options menu (seed, repeats, randomise,
  timeout, run mode, workers). No realtime check: nothing backs it. The
  in-process run mode is hidden in the GUI, since it would stall the UI.
- "Copy repro command" copies a CLI command that reruns exactly one test:
  `--tests <names>` (selects tests by name) with the run's seed and
  strictness.
- Stop calls `Scheduler::cancel(reason)`; tests that never ran are reported
  skipped ("cancelled").
- eacp: the progress bar (and any grouped rows) is built locally in Stressor
  first, then upstreamed to eacp as PRs to develop. Grouped/tree rows are no
  longer required, with one plugin per run.

## Self-tests

Fixtures broken on purpose in `Tests/HostFixtures` (NaN out, allocates in process,
state not restored, a crash in a chosen test, a hang, a locale change): each test
must catch its bug and pass on the clean fixtures and on Gain and Synth, in CI on
all three platforms. Done: NaN out (`HostFixtureBrokenNaN`), allocates
(`HostFixtureBrokenAllocates`), state not restored (`HostFixtureBrokenState`,
with `HostFixtureDependentState` as its clean twin), discrete state not
restored (`HostFixtureBrokenDiscrete`), a crash (`HostFixtureBrokenCrash`), a
hang (`HostFixtureBrokenHang`), a locale change (`HostFixtureBrokenLocale`,
whose creation switches `LC_NUMERIC`), NaN once a parameter moves
(`HostFixtureBrokenAutomation`, caught by "Automation" only) and a crash at
process exit (`HostFixtureBrokenExitCrash`, a warning, not a failure).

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
     `Runner`/`planJobs`, `Event`/`ResultBuilder`, `Report` (JUnit, JSON,
     text) and `AllocationCheck`; the core tests "Open plugin (cold)",
     "Open plugin (warm)", "Plugin info", "Plugin state", "Automatable
     Parameters", "Audio processing", "Fuzz parameters", "Plugin state
     restoration" (byte-identical from 8) and "Allocations during process" (9);
     self-tests over the VST3, CLAP and AU fixtures and two broken fixtures
     (`HostFixtureBrokenNaN`, `HostFixtureBrokenAllocates`).
   - Done (1b): the `WorkerPool` (`Hosting/Workers/`, under `ScanCoordinator`
     now: N children, a per-group cap, per-job timeouts, stdout streamed line by
     line from `poll()`, `crashed`/`timedOut`/`notLaunched` told apart) and
     `Tools/Stressor`: `StressorCore` (the `Scheduler`, the worker
     protocol, the CLI, discovery and the external validators) under a thin
     `Main.cpp`, where the GUI will be a third branch (`gui`). One binary is the CLI,
     its validation worker (`--makeasound-validate <base64 JSON | @file>`, a
     list of jobs, one flushed `MAKEASOUND_VALIDATE:` line per `Event`) and
     its scan worker (Apps/ScanProtocol, so discovery's
     scans run plugin code out of process too). The CLI: `--strictness-level`,
     `--timeout-ms`, `--repeat`, `--randomise`, `--random-seed` hex or decimal,
     `--sample-rates`, `--block-sizes`, `--skip-gui-tests`, `--disabled-tests`
     file or list, `--verbose`, `--output-dir`, `--junit-xml`,
     `--json-results`, `--jobs`, `--run-mode per-test|per-plugin|in-process`,
     `--max-per-plugin`, `--fail-fast`, `--no-external`/`--external`, and
     `list-tests` (`--validate <plugin>` is still taken, as
     an undocumented alias). The `Scheduler` folds each worker's events with
     `ResultBuilder`; a worker that dies pins an error on the test it had
     started (or its first), with how it died and its stderr tail, and in
     per-plugin mode the rest go on in a new worker; the scheduler's own
     watchdog kills a test that goes `--timeout-ms` plus 3 s of grace
     without an event (a test's expectations, log lines and
     `TestContext::resetTimeout` send one at most every second, as
     pluginval's timeout resets on every log message);
     `expectedDurationMs` is the hook for longest-first. auval runs as a job
     of its own (`/usr/bin/auval -strict` over a registered Audio Unit, never
     installing one), reported as a test named "auval". The executable exports only the operator
     new/delete family (`makeasound_enable_hosting(... EXPORT_ALLOCATORS)`,
     `CMake/AllocatorExports.txt`), so "Allocations during process" is live in
     every run mode and catches `HostFixtureBrokenAllocates` through the tool.
     Fixtures `HostFixtureBrokenCrash` (a null write in process) and
     `HostFixtureBrokenHang` (process never returns); `StressorToolTests`
     drive the binary.
   - Benchmark of the run modes (MacBook M5 Max, 18 cores, Release; wall ms,
     the lower of two runs; `--skip-gui-tests --no-external`, seed 0x2a,
     rates 44100, 48000, 96000 and blocks 64 to 1024; one plugin per run):

     | plugin (strictness) | in-process | per-plugin 1 | per-test 1 | per-test 8 | per-plugin 8 |
     | --- | --- | --- | --- | --- | --- |
     | Gain (5) | 83 | 164 | 417 | 232 | 167 |
     | Gain (10) | 84 | 165 | 599 | 297 | 166 |
     | Synth (5) | 80 | 167 | 415 | 231 | 167 |
     | Synth (10) | 96 | 167 | 598 | 299 | 164 |
     | Pro-Q 3 (5) | 184 | 289 | 566 | 283 | 281 |
     | Pro-Q 3 (10) | 270 | 346 | 832 | 382 | 348 |
     | Pro-C 2 (5) | 200 | 299 | 598 | 283 | 303 |
     | Pro-C 2 (10) | 249 | 337 | 828 | 382 | 335 |
     | Serum 2, two classes (5) | 467 | 683 | 1549 | 550 | 465 |
     | Serum 2, two classes (10) | 11412 | 11489 | 12947 | 5917 | 6505 |

     All five in one Stressor run, 8 workers: 1015 (per-test) and 552
     (per-plugin) at 5; 6673 and 6610 at 10. We ran 6 tests per class at 5
     and 9 at 10. The first run had our in-process Gain at 1428 ms at 10,
     almost all of it `onAudioThread` waiting on the event loop's ~25 ms
     tick; waking the loop when the audio work ends took "Audio processing"
     from 390 to 2 ms and "Fuzz parameters" from 830 to 1 ms. Our tests now
     take milliseconds, so a job is mostly its spawn and module load, about
     55 ms ((per-test 1 - in-process) / jobs), 70 to 110 ms per per-plugin
     worker. Serum 2 at 10 is "Plugin state restoration" (about 5 s per
     class: one `setState` per parameter), the critical path in every
     parallel mode. Stressor passes all five at both levels. Decision so
     far: per-test is the default run mode, with jobs = cores (clamped to
     8), for its isolation; with the tests this fast, per-plugin now ties or
     beats it (552 against 1015 for the five at 5), so the default is open
     again (below).

   **Findings and open issues after phase 1.**

   Every planned test that no hosting gap blocks is done, "Basic bus" and
   "Bus layout processing" included (blocked by buses until phase 2's layout
   queries, below; done in phase 3), the editor tests and the locale check's
   editor half (blocked by the editor/GUI until phase 3's editor support,
   below), and "Plugin programs" (blocked by programs until phase 2's program
   API, below; done in phase 3). Nothing is blocked now.

   Next (not started unless marked):
   - Longest-first scheduling from recorded per-test durations (the
     `Scheduler` already orders by `expectedDurationMs`; nothing records
     them yet).
   - `clap.configurable-audio-ports` (and `clap.audio-ports-config`) in
     MakeASound's own CLAP adapter, so a MakeASound plugin hosted as CLAP
     shows every layout it takes (phase 2's open list).
   - `clap.audio-ports-activation` on the CLAP host, so a CLAP port can be
     switched off.
   - The AU aux-bus gaps: aux elements neither reshaped nor switched off
     (phase 2's open list).
   - A user-facing `Scheduler::cancel(reason)` (today a run ends only by
     finishing, a timeout or `--fail-fast`); in progress as phase 4's R1.
   - The progress bar for phase 4, built locally in Stressor first and
     upstreamed to eacp afterwards (no longer waiting on eacp).

   Blocked on the user:
   - The default run mode (the open decision below).

   Still unverified: third-party plugins' bus layouts; this build's Gain and
   Synth as Audio Units through Stressor (not registered without
   installing); a unity build of this tree on macOS (Linux's builds since
   phase 3's combined programs and editor tree, Windows' passes, below).

   - Done: "Discrete parameter state restoration" (8): per discrete
     parameter (`stepCount > 0`; automatable, not the bypass) a value in 0.1
     to 0.9, the state saved and restored, the value read; a value 0.4 away,
     the same state restored, the read again equal within 0.0001. The test's
     sequence starts over (a copy of the run's generator), so the n-th
     discrete parameter takes "Plugin state"'s n-th draw, and a parameter the
     state does not hold keeps "Plugin state"'s value, which we replay. All
     three state tests set values unsnapped (`setUnsnapped`, JUCE's
     `setValue`). Fixture `HostFixtureBrokenDiscrete` (a load that writes a
     step only when it sees it change); fails it, passes the clean ones. On
     the three third-party plugins, Pro-Q 3 and Pro-C 2 fail on "MIDI CC",
     Serum 2 on "Bank".
   - Done: the replay caveat. "Plugin state"'s values are replayed only when
     "Plugin state" runs before it in the run (at this strictness, not in
     `--disabled-tests`).
   - Done: "vst3 validator", Steinberg's validator as an external job.
     `Tools/Stressor/VST3Validator.cmake` CPM-fetches the vst3sdk umbrella
     at the vendored tag (v3.8.1_build_84) with only its `public.sdk`
     submodule, and builds `vst3validator` beside Stressor over the
     vendored `vst3sdk-hosting` (its own executable). The rules: VST3 only,
     strictness 5 and up, `-e` above 5, `-q` unless `--verbose`, passed iff
     it exits 0; once per class. `--external` takes `vst3validator`.
     Verdicts: Pro-Q 3 fails ("Scan Programs": "Programlist 000 (id=0): No
     name"); Pro-C 2 fails the same way in about one run of four, flaky
     inside Steinberg's validator itself; Serum 2, Gain and Synth pass.
     (Removed since, at the user's request: see phase 4.) Before the
     removal it was checked against Steinberg's own `validator` target built
     from the full vst3sdk at the same tag (identical verdicts and timings):
     most JUCE plugins failed it genuinely ("Scan Programs": one program
     with no name; often "Parameter Bypass persistence"), and the slow ones
     were slow inside the plugin (Beat Scholar spent 19 of its 26 s in
     "Process Format", in setActive at 384 kHz and 1.23 MHz; 86 s with
     `-e`).
   - Done: the CLI's "to repeat this run" line and the reports' `command`
     quote each argument (`quoteArgument`).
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
   - Done: "Plugin state" and "Plugin state restoration": non-bypass
     automatable parameters only; a VST3 state is both the component and the
     controller chunk, in JUCE's order; one synchronous `setState` of the
     saved state first, then per parameter a random value, a restore and the
     value back within 0.1; the state saved after must be byte-identical from
     strictness 8. Restoration sets the very values "Plugin state" set before
     it rather than fresh ones (we replay "Plugin state"'s sequence), so a
     parameter a plugin does not persist (Pro-C 2 "MIDI CC") passes; a
     stricter mode is an open decision below. Fixtures
     `HostFixtureDependentState` (a dependent parameter; passes) and
     `HostFixtureBrokenState` (its load swaps Low and High Cut; fails from
     8). Pro-Q 3, Pro-C 2 and Serum 2 now pass at 10 over four seeds. At 6 a
     load that ignores a parameter cannot be caught (only the bytes from 8
     do).
   - Done: "Automation" (3), "Parameters" (7) and "Parameter thread safety"
     (7), in `Validator/ParameterTests.{h,cpp}`. Automation: a prepare per
     rate and block size, a note channel and number drawn (a note only for
     an instrument), 32-sample sub-blocks each after up to min(10, n) random
     values; no NaN or infinity in the block's output. From 6 subnormals
     fail it. Values reach the plugin through `setParameterFromAudioThread`
     at offset 0, as JUCE's hosted `setValue` from the test thread does.
     Parameters reads every non-bypass automatable parameter's info and
     accessors and checks nothing. Parameter thread safety runs 500 rounds
     of values from the message thread (`callAsync`, its own copy of the
     sequence) while the audio thread sets every parameter and processes 500
     blocks of 32 at 44100 Hz, and checks nothing. It always overlaps the
     two threads. Fixture `HostFixtureBrokenAutomation` (NaN once its Drive
     passes 0.5): Automation fails it, every other test passes it.
   - Done: "Non-releasing audio processing" (6), "Ensuring that the locale
     does not change during execution" (1, without the editor) and "Process
     called with a larger than prepared block size" (8), in
     `Validator/ProcessingTests.{h,cpp}`. Catalogue order: Non-releasing
     right after "Audio processing"; the parameter tests then the locale
     test after "Discrete parameter state restoration"; the larger block
     test after "Allocations during process".
     Non-releasing: one prepare at the first spec, then a prepare per spec
     with no release, a note (channel, then number) drawn per spec, 10
     blocks, and for an instrument a note on at min(10, block) and off in
     the last block, velocity 0.5. It skips a VST3 prepare at the spec the
     plugin already has, as JUCE's VST3 host does. There is no release to
     leave out (hosting gap): every `prepare()` already stops the plugin, as
     JUCE's does when called twice, so "Audio processing" is this test
     without that skip. The larger block test logs "INFO: Skipping test for
     plugin format" and passes for every format, CLAP included:
     `activate`'s `max_frames_count` bounds every block, as VST3, AU, AUv3
     and AAX bound theirs. The locale check reads `setlocale(LC_ALL,
     nullptr)` after a load, a prepare and 4 blocks and compares it against
     the value just before its own load, then sets that one back; it logs
     the locale at startup (read at static init) and at shutdown as INFO
     lines, and a locale already changed before the load is an INFO, not a
     failure. Comparing against the startup locale alone would hold only for
     one plugin per process; here a process may load several, so `runJob`
     and Stressor's in-process discovery set the C locale back after every
     job and scan (`Validator/Locale.h`, `ScopedLocaleRestore`), and one
     plugin's change no longer fails the next plugin's locale test nor turns
     the tool's own output into "3,5 s" (found on Linux in an in-process run
     of BrokenLocale beside Gain). A plugin that changes the locale once per
     process (at module load) is caught only where this test's load is the
     first, as per-test workers are. It needs no GUI, so it runs under
     `--skip-gui-tests`; the editor half waits for the GUI tests. Fixture
     `HostFixtureBrokenLocale`: the locale test fails it, every other test
     passes it, in every run mode and beside a clean plugin in one process.
     Verdicts (MacBook, strictness 10, seed 0x2a): all six pass Gain, Synth,
     Pro-Q 3, Pro-C 2 and Serum 2.
     Also verified, before the locale fix above, on Windows (x64, MSVC
     14.52, Release, normal and unity trees: validator and tool suites 52/52
     three times, full ctest 1206/1208 with only the two known
     `HostingWorkerPool` "\r\n" failures, since fixed (below); BrokenLocale switches to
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
   - Done (phase 3): "Audio processing" is Non-releasing's body
     (`runAudioProcessing` in `ProcessingTests.cpp`) with a `release()`
     before every prepare, so a drawn channel and note, a note only for an
     instrument, on at min(10, block size), velocity 0.5, and every spec
     logged.
   - Done: the AU path of Parameter thread safety no longer drops past 256
     audio-thread values a block: the scheduled events are sized from the
     parameter count at prepare, a second value of one parameter replaces its
     event, and an overflow is counted (`takeDroppedParameterChanges()`).
   - "Automation" keeps setting values at offset 0 before each 32-sample
     sub-block (a value on each parameter, then a process of the
     sub-block), now that hosted plugins take sample-accurate changes: by
     design, not a gap.
   - The benchmark paragraphs' test counts ("We ran 6 tests per class at 5
     and 9 at 10", "11 tests per class") predate the six tests above and
     phase 3's bus, programs and editor tests; `list-tests` now gives 14 core
     tests per class at 5 and 24 at 10 (15 and 25 on Windows, with "Editor
     DPI Awareness"), one more for a VST3 with "vst3 validator"; 11 and 19
     with `--skip-gui-tests`. The benchmarks above ran with
     `--skip-gui-tests`.
   - Open decision: an optional stricter mode for state restoration, with
     fresh random values and non-persisted automatable parameters flagged
     rather than passed by the replayed values.
   - Open decision: the state tests set unsnapped values (between steps),
     as JUCE's hosted `setValue` does; kept, though a host would snap them.
   - Closed: how often the vst3 validator runs per module. It was removed
     at the user's request (phase 4).
   - Open decision: the default run mode. With the tests in milliseconds,
     per-plugin ties or beats per-test in every row but Serum 2 at 10;
     per-test keeps the crash isolation.
   - Done: a worker that settled every job it had and then ends badly (a
     crash or a non-zero exit at exit or unloading the plugin, or no exit
     within the timeout plus grace after its last test, when it is stopped)
     is a warning on its plugin, never a test result: `Scheduler::onWarning`
     (one line naming the worker's last test, with its stderr tail), and
     `PluginReport::warnings`. The console prints `WARN  <plugin>` and the
     line, plus "N warning(s)" after the summary; the exit code stays the
     tests'. JSON: a top-level `"warnings"` array of text, always written
     (empty for a clean run), beside an unchanged `summary`, as the other
     additions are: a reader that does not know a key ignores it. JUnit:
     the plugin's `<testsuite>` gets a `<system-err>` after its testcases
     (Ant's schema), only when there are warnings: no testcase, so no count
     a CI compares moves. The text log: "Warning: ..." lines. Fixture
     `HostFixtureBrokenExitCrash` (passes every test; once prepared, it pins
     its module, `RTLD_NODELETE` or `GET_MODULE_HANDLE_EX_FLAG_PIN`, so a
     static destructor faults at process exit on every platform, not in
     the host's unload; a scan never prepares, so discovery stays clean).
     Per plugin it is one warning; per test one per worker that prepared it.
     A worker that dies between two jobs with jobs left still charges the
     next one ("crashed in this test"): `started` comes before the load, so
     that can only be the previous job's teardown after its `finished`,
     which `Runner` puts inside the job (`unloadPlugin()` before
     `finished`); only process exit is outside every job.
   - Done: direct `Scheduler` unit tests (`Tests/SchedulerTests.cpp`, gated
     on `StressorCore`, which `MakeASoundTests` now links), over
     `Tests/FakeValidateWorker.cpp`, a stand-in worker launched exactly as
     the real one (`SchedulerSettings::executable` is the seam; no other was
     needed): each job's name picks pass, fail, crash, die, hang, stubborn
     or `slow:<ms>`, the plugin's classId how the worker exits (exit-crash,
     exit-code, exit-hang), and it prints the jobs it got as a plain line,
     which `onWorkerOutput` hands the suite. Cases: workers per test and per
     plugin, longest-first order and ties, a crash per test and per plugin
     (the rest requeued), a death before a job's `started`, a worker that
     cannot launch, a timeout, the watchdog timing each test rather than the
     worker, the stop grace (a SIGTERM the worker answers, one it ignores),
     `--fail-fast` per plugin (the running worker stopped) and per test (the
     queued dropped), the three exit warnings, and in-process mode. The CLI
     (`App.cpp`) is still tested only through the binary.
   - Done: the `Scheduler` sets a stop grace, `SchedulerSettings::stopGraceMs`
     = 1000 ms, on its pool (`setStopGraceMs`): a worker past its timeout,
     or a per-plugin worker whose plugin `--fail-fast` stopped, is now
     `WorkerPool::stop`ped (SIGTERM, then the kill) instead of cancelled, and
     the external validators' pool timeouts get the same. SIGTERM's default
     action ends a process at once, so only a worker that handles it waits:
     a second is ample to close a port or flush a file, and small beside a
     test's timeout plus 3 s. The scheduler settles the job at once and
     drops the stopped worker's later lines and end; its slot stays taken
     until it goes. The destructor still kills at once. Windows cannot send the request (see the `WorkerPool` entry), so
     there nothing changes.
   - Verified, these three (MacBook, macOS, default build type, CLAP on):
     full ctest 1689/1689, `MakeASoundCoreTests` 16/16, and the Scheduler
     and StressorTool suites (44 cases) five times over with
     `--repeat until-fail:5`. Then with phase 3's bus tests, on all three
     (macOS on the MacBook, default build type; Windows x64 MSVC Release,
     tests in the desktop session; Linux Fedora aarch64 gcc 16 Release; CLAP
     on): full ctest 1695/1695, 1281/1281 and 1397/1397,
     `MakeASoundCoreTests` 16/16, and the Scheduler, StressorTool and
     Validator suites three times over (`--repeat until-fail:3`); Windows
     also as a unity build (`MAKEASOUND_CI_BUILD`), whole ctest passing. The
     fixture's pin holds on both (`GET_MODULE_HANDLE_EX_FLAG_PIN`;
     `RTLD_NODELETE` on glibc), and Windows reads the fault in the DLL's
     static destructor at process exit as a crash, so the warning says
     "crashed" there too.
   - Done: the validator, the `WorkerPool`, Stressor and their tests use
     eacp's threads, locks, strings, files and environment helpers instead
     of hand-rolled ones, as `develop` does elsewhere (commit acb9d76).
     Verified on its own: macOS 1763/1763, Linux 1372/1372, Windows all but
     the two `HostingWorkerPool` "\r\n" failures below, since fixed.
   - Done: gcc's `-Wmissing-field-initializers` no longer fires on the
     catalogue's designated initializers: every `Test` member an entry may
     leave out has a default member initializer, `{}` included (`Test.h`).
   - Done: the two Windows `HostingWorkerPool` failures
     (`linesStreamBeforeTheJobEnds`, `aCrashKeepsWhatTheJobWrote`): the fake
     scan worker puts its stdout in binary mode before `main()`
     (`Tests/BinaryStdout-Windows.cpp`), so the pool sees the bytes it
     prints; real workers keep text mode, which the pool and the decoders
     take.
   - Verified, the combined tree (the eacp adoption, phase 3's bus tests and
     the Scheduler work above; CLAP on): full ctest macOS 1695/1695, Linux
     1397/1397, Windows 1281/1281, `MakeASoundCoreTests` 16/16 on all three,
     and a Windows unity build (`MAKEASOUND_CI_BUILD`) passing. No known
     failures remain on any platform.
   - Verified on Windows (x64 MSVC, Release; tests in the desktop session)
     and Linux (Fedora aarch64, gcc, Release): everything builds, the
     `vst3validator` target included, and the whole ctest passes twice
     (Linux 1146 of 1146; Windows 1062 of 1064), the WorkerPool, scan and
     tool suites five more times each; Stressor at 10 passes Gain and
     Synth on both, "vst3 validator" and "Discrete parameter state
     restoration" included, "Allocations during process" skipped on
     Windows as designed. The two Windows failures were older than this
     work: `HostingWorkerPool/linesStreamBeforeTheJobEnds` and
     `aCrashKeepsWhatTheJobWrote` expect the fake worker's exact bytes, but
     its text-mode stdout wrote "\r\n" for "\n" there (and "\r\r\n" for
     "\r\n"); fixed since (binary stdout, above). Still unverified: Windows crash classification (NTSTATUS;
     `abort()` reads as exit 3) and `killDescendants` through job objects
     beyond the suites; third-party plugins off macOS.
   - `WorkerPool` gaps left: eacp's `Process` still buffers a child's whole
     output (`WorkerResult::output`), so the line cap bounds only the line
     buffer; per-group caps and priorities (one shared cap today); POSIX
     `killDescendants` misses descendants that change process group;
     `Apps/PluginScanner` still polls with a 5 ms sleep. (The `Scheduler`
     now sets a stop grace, above.)
   - auval sees only installed or registered components, so it cannot
     validate the AU test fixture without installing it; the tool tests use
     Apple's `aufx:dely:appl` instead.
   - Open: longest-first scheduling from recorded per-test durations
     (`expectedDurationMs` is the hook; see Next above).
2. The hosting gaps above.
   - Done: release and reset on every hosted format. `HostedPlugin::release()`
     (message thread, never beside `process()`, JUCE's `releaseResources()`)
     and `isPrepared()`; `reset()` is `Processor`'s own (audio thread, between
     blocks), now forwarded. VST3: release is `setProcessing(false)`,
     `setActive(false)`, every audio and event bus off; reset is
     `setProcessing(false)` then `(true)`, the flush the spec allows on that
     thread (`setActive` is the message thread's). AU: release is
     `AudioUnitUninitialize`; reset `AudioUnitReset` on the global scope, from
     the audio thread. CLAP: release holds blocks off, `stop_processing()`
     (as the audio thread) and `deactivate()`, then flushes queued edits;
     reset is `clap_plugin::reset()` inside the audio-thread scope while
     active, guarded like `process()`. Released, `process()` renders nothing
     (CLAP clears the outputs, VST3 and AU leave them, as before the first
     prepare) and `setParameterFromAudioThread` refuses. Release is on
     `HostedPlugin` only: `Processor`/`Plugin` have no release, so nothing
     calls one on MakeASound's own plugins.
   - Done: bus layouts on every hosted format, over the existing
     `acceptsLayout()` + `prepare(spec.layout)`. A hosted plugin's
     `getBusLayout()` is now the layout it is in; in a layout handed to
     `prepare()` a bus of 0 channels is off and a VST3 aux bus it ships off is
     switched on by setting `activeByDefault`. `supportedChannelCounts(isInput,
     bus, maxChannels = 8)` (0 to max, each asked of `acceptsLayout()` with
     that bus changed, and for a main bus turned down alone again with the
     other side's main bus at the same count, as JUCE's
     `Bus::isLayoutSupported`) and `virtual supportedLayouts(maxChannels = 8)`
     (the current layout first, then every combination of the per-bus counts
     `acceptsLayout()` takes, at most `maxLayoutProbes` = 4096 asked). VST3:
     `setBusArrangements` probing (a layout equal to the current one is taken
     without asking; counts past 8 asked as that many speakers rather than
     `kEmpty`), `activateBus` per the layout. AU:
     `kAudioUnitProperty_SupportedNumChannels`, now read as Apple documents
     it (`{-1, -1}` in equal to out, `-2` independent, below -2 a maximum, 0
     only where an entry says 0), main buses only. CLAP: the host now asks
     `clap.configurable-audio-ports` (`can_apply_configuration`, every port
     requested, mono and stereo typed) and `clap.audio-ports-config` (+
     `-config-info`, whose entries `supportedLayouts()` adds and may change
     the port count); `prepare()` applies a different layout inactive
     (`apply_configuration`, else `select`) and reads the ports back; it
     offers the host side `clap.audio-ports-config` (a no-op `rescan`).
     `HostFixtureEffect` now takes mono main buses and a stereo or no
     sidechain, and `HostFixtureInstrument` lets its notes go on `reset()`;
     the CLAP stub offers both port extensions on request and checks `reset`
     is [audio-thread & active]; a VST3 stub component records the lifecycle
     and bus calls. Suites: HostedVST3 30, HostedAU 38, HostedCLAP 52,
     HostedAURobustness 10, full ctest 1612/1612 (MacBook, macOS, default
     build type, CLAP on).
     "Basic bus" and "Bus layout processing" are no longer blocked.
   - Open: a layout here is channel counts, not named layouts (5.1 and 6.0
     are one), and a VST3 is asked one arrangement per count
     (`arrangementFor`), so "Basic bus" can list only discrete counts.
   - Open: VST3 and CLAP allow layout questions only while inactive.
     `acceptsLayout()` on an active VST3 still calls `setBusArrangements`
     (as before, for a layout other than the current one); an active CLAP
     plugin answers from its configurations alone. The validator's bus
     tests `release()` first (phase 3).
   - Open: AU aux elements can be neither reshaped nor switched off; a unit
     with no `SupportedNumChannels` takes only what it has, though an
     `AUEffectBase` unit without it takes any count in equal to out.
   - Open: CLAP ports cannot be switched off (no `clap.audio-ports-activation`
     on the host); surround and ambisonic `port_details` are never sent.
   - Open: MakeASound's own CLAP adapter offers neither
     `clap.configurable-audio-ports` nor `clap.audio-ports-config`, so a
     MakeASound plugin hosted as CLAP shows only its declared layout (the VST3
     and AU builds show every layout `acceptsLayout` takes).
   - Done (phase 3): the validator's tests call `release()` (phase 3's first
     entry) and its comments no longer describe the old workaround.
   - Windows and Linux: the hosting suites pass there in the combined tree's
     full ctest (phase 1's findings; the AU parts are macOS-only by nature).
     Unverified: third-party plugins' layouts.
   - Done: SysEx of any length through the hosting conversions and the plugin
     adapters, by an out-of-line arena per `MIDI::Buffer`. `SysEx` keeps 32
     bytes inline (`SysEx::inlineBytes`; `maxBytes` stays as its old name); a
     longer one keeps the address of its bytes in that same inline array, so
     `sizeof(Event)` does not change, and is read through
     `SysEx::bytes()`/`begin()`/`end()`. The buffer's arena is sized by
     `reserveSysEx()` (`ProcessContext::prepare` gives each declared MIDI bus
     `defaultSysExCapacity`, 64 KiB, in and out); `Buffer::add`/`addSysEx`/
     `addFrom` copy a long dump into it, and when it is full drop it and count
     it in `sysExDropped()` (reset by `clear()`), never allocate. Copies of a
     buffer rebase their events onto their own arena; moves keep the storage.
     `Event::sysExReferring` lets an adapter hand a host's dump to
     `pushMidiIn`, which copies it. `MIDI::wireBytes` gives any event's bytes
     (a SysEx whole), and `toBytes` refuses a long SysEx rather than truncate
     it. Wired: `VST3HostedPlugin` (`kDataEvent` both ways), `HostedAudioUnit`
     (`MusicDeviceSysEx` in, the MIDI output callback out), `CLAPHostedPlugin`
     (`clap_event_midi_sysex` both ways, referring to the arena, so a long
     dump takes one slot of the input list like any event), the VST3, AU v2
     (`HandleSysEx`, staged through its own arena; MIDI out list grown to
     65 KiB), AUv3 and CLAP adapters, and `MidiManager::sendMessage(Event)`.
     Covered by the `Core/MIDI/*SysEx*` cases, `{VST3,AU,AUv3}/aLongSysEx...`,
     `CLAP/aSysExRoundTripsAtAnyLength`,
     `Hosted{VST3,CLAP,AU}/aLongSysExGoesInAndComesBackOut` (over
     `HostFixtureInstrument`, which echoes; VST3 and CLAP also check an output
     arena overflow), and the allocation suites
     (`Allocations/aLongSysExGoesThroughTheArenaOffTheHeap`,
     `pluginWrapperLongSysExBlockIsOffTheHeap`, and
     `longSysExBlocksAllocations` in `HostingAllocationDriver.h` for hosted
     VST3, CLAP and AU). Still open:
     - AAX is unchanged: its parser assembles into the 32-byte `sysExBuffer`
       and its output carries no SysEx (Pro Tools routes none to plugins).
     - The device queues and the standalone's `MidiSender` carry inline SysEx
       only (a long one from a block's arena would not outlive the block);
       `MidiSender::push` refuses a long one. A long dump from a port still
       needs callback mode.
     - `HostedAudioUnit` reads a dump only whole within one `MIDIPacket`; one
       a unit splits across packets is lost. AU output caps a dump at a
       packet's 65535 bytes.
     - Vector members other than `add`/`push_back` (`insert`, `create`,
       `assign`, ...) copy a long SysEx's address, not its bytes.
     - Windows and Linux: its suites pass there in the combined tree's full
       ctest (phase 1's findings; only the AU/AUv3 paths are macOS-only).
   - Done: sample-accurate automation into hosted plugins. Every
     `HostedPlugin` forwards the context's `paramChanges` at their offsets,
     after the block's `setParameterFromAudioThread` values and before the
     message thread's edits: VST3 as points in `inputParameterChanges` (a step
     as a point holding the previous value on the sample before it, unless one
     is there, then the new value; a ramp as its first and last samples, cut
     short of its parameter's next change), through `VST3ParameterChanges`, a
     fixed-room `IParameterChanges` that replaces the SDK's (which grew a queue
     past five points on the audio thread) for the input and the output; AU as
     `AudioUnitScheduleParameters` events (immediate, or ramped from the
     ramp's own start, negative when it began earlier); CLAP as
     `CLAP_EVENT_PARAM_VALUE` events, a ramp as a step every
     `HostedPlugin::rampStepSamples` (32), merged with the MIDI and sorted. The
     block-splitting walks are `ParameterChanges::forEachStep` (what the CLAP
     host uses) and `forEachSegment` (sub-blocks for a plugin's own process),
     with `nextFor` and `spanOf`, in the core. Room is fixed in `prepare()`
     (and kept across `release()`, which frees nothing; the next `prepare()`
     sizes it again for the layout it applies), and what has none is counted
     in `HostedPlugin::takeDroppedParameterChanges()`, never dropped silently
     (a CLAP ramp loses its middle steps first). The AU's `scheduledCapacity`
     (256, silently dropping the rest) is now `scheduledCapacity()`, one event
     per parameter plus `ProcessContext::defaultParameterChangeCapacity`, sized
     at prepare, and an audio-thread value set twice in a block replaces its
     event. Fixture `HostFixtureAutomation` (VST3, AU, CLAP, in
     `HostFixtures/Automation`) plays parameter A and B's value at every sample
     as its two channels; `HostedAutomationChecks.h` drives steps, ramps (one
     past the block's end), a ramp cut short by a step and the audio-thread
     order through each format, and the hosting allocation suites run
     automation on every parameter (`automationBlocksAllocations`, and inside
     `busyBlocksAllocations`). Left: an AU that does not schedule parameters
     itself (AUBase without `CanScheduleParameters`, which AUBase applies at
     once) sees every value at the block's start; a step reaches VST3 as two
     points, which a plugin reading only the last point per queue takes as one
     value; nothing checks the previousValue a hand-built list carries (a
     wrong one bends a VST3 step's approach); an AUv3 hosted through the v2
     bridge is untested here.
   - Verified together (release and layouts, long SysEx and automation
     combined): `lifecycleBlocksAllocations` in `HostingAllocationDriver.h`
     releases and prepares a plugin again, then runs automation on every
     parameter, a long dump and `reset()` between blocks, all off the heap
     (`Allocations/aReleasedAndPrepared{VST3,CLAP,AudioUnit}TouchesNothing`).
     Full ctest 1654/1654 (MacBook, macOS, default build type, CLAP on), and a
     unity build (`MAKEASOUND_UNITY_BUILD` and `_UNITY_BUILD_TESTS`) builds.
     Windows and Linux: the full ctest passes there with the later combined
     tree (phase 1's findings), these suites included.
   - Done: programs and presets. `Plugin` gained JUCE's program API,
     `numPrograms()` (0 by default), `programName(i)`, `currentProgram()` (-1
     for none or unknown) and `setCurrentProgram(i)`, all message thread, so a
     `HostedPlugin` answers them from the format and a MakeASound plugin
     publishes its own. Hosting, every name read once at load (CLAP: on first
     ask), a selection re-reading every parameter value and raising
     `parameterValuesChanged` on the `HostEditListener`: VST3 as JUCE's host
     reads it, the first `kIsProgramChange` parameter and the names of the
     `IUnitInfo` program list its unit carries (the component's, else the
     controller's; the root unit's list when its own has none), else the
     parameter's own text per step; current is that parameter's value over the
     count, and selecting sets it as a host edit (controller and the
     processor's next block). AU: `kAudioUnitProperty_FactoryPresets` (each
     preset's own number kept, so numbers need not be contiguous) and
     `PresentPreset` (current only when its number is a factory preset's;
     selecting sets the unit's own `AUPreset` again, found by number). CLAP:
     the module's `clap.preset-discovery-factory` (`Hosting/CLAP/CLAPPresets`,
     `discoverCLAPPresets`: every provider init()ed against an indexer, each
     location of kind PLUGIN asked for its metadata, a preset kept when it
     names this plugin's id or none), loaded through `clap.preset-load`
     (`from_location(PLUGIN, null, key)`); the host now offers
     `clap_host_preset_load`, whose `loaded()` is how a CLAP current program
     is known. Plugin side: VST3 publishes two programs or more as JUCE's
     wrapper does, a "Factory Presets" `ProgramList` on the root unit whose
     program-change parameter is its id, `'prst'` (`juceVst3ProgramId`, no
     longer only reserved), registered after the plugin's own parameters and
     never when a plugin parameter has that id; `setParamNormalized('prst')`
     selects the program and restarts the host's values (the same value in the
     processor's parameter changes is let go). AU v2: `GetPresets` (numbered
     by index, named at construction) and `NewFactoryPresetSet`, the current
     program the present preset from construction. CLAP: `clap.preset-load`
     (load key the index in decimal, location kind PLUGIN, `loaded()` or
     `on_error()` told) and a `clap.preset-discovery-factory` beside the
     plugin factory in `clap_entry`: one provider per module whose `init()`
     makes an instance of each class (no host, no wrapper) to read its program
     names and declares one PLUGIN location, "Factory Presets", only when a
     class has programs. Fixture `HostFixturePrograms` (VST3, AU, CLAP, in
     `HostFixtures/Programs`): three programs setting its Gain, its current
     program following Gain so a state load brings it back.
     `HostedProgramsChecks.h` drives names, current, selection (values
     re-read, the listener told, the processor applying it) and out-of-range
     indices over it, and a fixture without programs answers none, in
     `HostedProgramsTests.cpp`, `HostedCLAPProgramsTests.cpp` (plus the
     discovery itself) and `HostedAUProgramsTests.cpp`. No shipped identity
     moved and `Tests/Identity/` is unchanged: only a plugin with programs
     gains the VST3 parameter, and none of the test plugins has any.
     Steinberg's validator passes the fixture's program list. Suites (macOS,
     MacBook, default build type, CLAP on): HostedVST3 38, HostedAU 47,
     HostedCLAP 61, HostedAURobustness 10; full ctest 1707/1707. Windows
     (MSVC x64, default build type, CLAP on, run on `win-desktop`): full
     ctest 1290/1290. Linux (Fedora aarch64, gcc, Release, CLAP on): full
     ctest 1406/1406.
   - Open: program names are read once; a plugin that rebuilds its list
     (VST3 `notifyProgramListChange`, AU `FactoryPresets` property change,
     a CLAP provider's new presets) is not re-read until it is loaded again.
   - Open: CLAP presets in files (locations of kind FILE, file types, sound
     packs) are not crawled, so only a plugin's own PLUGIN-kind presets are
     programs; and a fresh CLAP instance's current program is -1 until a
     preset is loaded (CLAP cannot ask which preset an instance is on).
   - Open: a VST3 program change that reaches a MakeASound plugin only
     through the processor's parameter changes (a host that never sets the
     controller) is ignored; the plugin's own program change (from its
     editor) is not reported to the host; and a host edit queued for the
     processor before a selection can still land after it.
   - Open: MakeASound's AUv3 still answers an empty `factoryPresets`, and
     AAX and the standalone publish no programs.
3. Full coverage: buses, programs, editor tests, thread safety, the external
   validators as jobs, the remaining broken fixtures.
   - Done: `release()` in the processing tests. "Audio processing" releases
     before every prepare (Non-releasing never does, and still skips a VST3
     prepare at the spec it has); "Automation" before its first prepare and
     every spec's; "Parameter thread safety" before its prepare. On a test's
     fresh instance the first release is a no-op. "Automation" now logs
     every spec ("Testing with sample rate 44100 and block size 64 and
     sub-block size 32"), not only in a verbose run.
   - Done: "Audio processing" and Non-releasing share one body
     (`runAudioProcessing`, `ProcessingTests.cpp`); see phase 1's findings.
   - Done: "Basic bus" (4) and "Bus layout processing" (4), in
     `Validator/BusTests.{h,cpp}`, catalogued after the locale test.
     Both start prepared at the first spec, then released, and end prepared
     at that spec again. Basic bus logs "Inputs:", "\tNamed layouts: …",
     "\tDiscrete layouts: …", "Main bus num input channels: N" and output,
     enables every bus and disables the non-main ones, each refusal only a
     "!!! WARNING: … failed" line, and expects the starting layout back
     ("Unable to restore default layout"). Its lists come from
     `supportedChannelCounts(isInput, bus, 32)`: a named layout is JUCE's
     name for a count from 1 to 8 ("Mono" … "7.1 Surround"), a discrete one
     "Discrete #n" for every count; JUCE asks a named and a discrete set of
     one count apart (and a VST3 here is asked `arrangementFor(n)`, its 6.1
     and 7.1 Music at 7 and 8), the phase 2 limit. JUCE's `setBusesLayout`
     on a released instance is `acceptsLayout()` and, taken, a `prepare()`
     in that layout and a `release()`, since the hosting library applies a
     layout only through `prepare()`; enableAllBuses sets every aux bus
     active, and a bus with no channels keeps none (no last layout to return
     to). Bus layout processing: the starting layout and every combination
     of off, mono and stereo over up to 6 buses (inputs as the low digits;
     none with the main output off, nor an effect's main input), each tried
     at the first rate and block size with a release, the question
     (`acceptsLayout()`), and when taken a prepare in it and, with a channel
     on, 4 blocks of noise; it logs "Total candidate layouts to test", the
     verbose "Trying layout: in […] out […]" and "setBusesLayout() rejected
     the layout", and "Layouts tested: N, accepted by setBusesLayout: M",
     and expects nothing of the output. An aux bus is "Disabled" in a
     description while it is off (`activeByDefault` false, as a VST3
     sidechain ships), and a candidate with channels turns it on. A layout
     `prepare()` does not apply is processed in the one it keeps and logged
     (verbose). `TestContext` gained `prepareToProcess(plugin, rate, block,
     layout)`, whose context is the layout the plugin is in afterwards. Over
     the fixtures: `HostFixtureEffect` as VST3 lists mono and stereo on all
     three buses, enables and disables its sidechain, and takes 7 of 13
     layouts; as an AU (sidechain fixed at mono) its sidechain cannot be
     disabled (the warning) and it takes 3; as CLAP (no port configurations
     in our own adapter) it lists only stereo mains and a mono sidechain,
     cannot disable it, and takes 2 (its own counts twice).
     `HostFixtureInstrument` takes stereo only (2 of 3). Suites: Validator
     24, ValidatorCLAP 4, ValidatorAU 3; full ctest 1675/1675 and
     MakeASoundCoreTests 16/16 (MacBook, macOS, default build type, CLAP
     on). Stressor at 5 and 10 passes Gain and Synth as VST3 and CLAP (10
     and 18 tests per class) and Apple's AUDelay and DLSMusicDevice, auval
     included. Windows and Linux: the suites pass there too; the combined
     tree's full ctest is 1695/1695 (macOS), 1397/1397 (Linux) and 1281/1281
     (Windows) (see phase 1's findings for the runs). Limit: layouts here
     are channel counts only (phase 2's open list), so a named layout is a
     count's JUCE name and two layouts of one count are one. Unverified:
     third-party plugins' layouts, and our own Gain and Synth as Audio Units
     through the tool (not registered without installing).
   - With these two, `list-tests` gives 10 core tests per class at
     strictness 5 and 18 at 10 (11 and 19 for a VST3, with "vst3
     validator").
   - Done: "Plugin programs" (2), catalogued right after "Plugin info", over
     phase 2's program API: "Num programs: N", in a verbose run "Program i
     name: …" for each, "All program names checked", then with programs
     "Changing program", five verbose "Changing program to: n" from the
     test's own sequence, and "Resetting program to: n", or "!!! WARNING:
     Current program is -1... Is this correct?" when the plugin answered -1.
     Nothing is expected (a plugin passes by surviving). It runs on the
     message thread, where the hosting library wants program changes. Over
     the fixtures: `HostFixturePrograms` as VST3 and AU names its three
     programs and resets to 0; as CLAP it starts at -1 and ends with the
     warning (phase 2's open item); `HostFixtureEffect` logs "Num programs:
     0". Every core test passes on the programs fixture in all three formats
     (its VST3 'prst' parameter moved by the state and parameter tests like
     any other). Built apart from the editor tests below and verified there
     first: Validator 27, ValidatorCLAP 5, ValidatorAU 4, StressorTool 27
     (macOS); Stressor at 10 passed the fixture as VST3 (19 core tests and
     "vst3 validator") and CLAP (19). Windows and Linux: the validator and
     hosting suites passed in the full ctest runs of phase 2's entry. The
     combined tree's runs are below the editor tests.
   - Done: the editor tests and the locale check's editor half, in
     `Validator/EditorTests.{h,cpp}`, with these names, levels and log lines:
     "Editor" (2: opened cold then warm, "Unable to create editor" and "...
     on second attempt", "Time taken to open editor (cold|warm)" verbose),
     "Open editor whilst processing" (4: released, prepared at the first
     rate and block size, a thread processing noise without a pause, the
     editor opened once its first block is done and expected), "Editor
     Automation" (5: every parameter, bypass and non-automatable included,
     to a random value 10 ms apart for 1 s, 10 s above 5: pluginval's 100
     or 1000 rounds as the time they were meant to take, at least 10 or 100
     rounds, since a 10 ms sleep on the macOS CI runners takes 35 to 40 ms
     and the count ran four times longer there), "Editor stress"
     (6: released, "Testing opening Editor with released processing" and
     "... with 0 sample rate and block size", prepared again), "Editor DPI
     Awareness" (3, Windows only: opened inside JUCE's
     `ScopedDPIAwarenessDisabler`, `Validator/DpiAwareness-Windows.cpp`, a
     per-monitor-aware thread switched to unaware) and "Background thread
     state" (7: editor open, state saved, random values, state restored, 2
     s); the locale check now releases, logs "Opening editor...", opens and
     closes the editor and prepares again before comparing. Catalogued:
     "Editor" and "Open editor whilst processing" after "Plugin programs",
     "Editor Automation" after "Automation", "Background thread state" after
     "Parameters", "Editor stress" and "Editor DPI Awareness" after the bus
     tests. Each is `needsGui`, so `--skip-gui-tests` leaves them out
     (`list-tests` marks them ", GUI"); the locale check still runs then,
     without its editor half (the phase 1 decision). "Editor", "Open editor
     whilst processing", "Editor stress", "Editor DPI Awareness" and the
     locale half do nothing for a plugin without an editor, and "Editor
     Automation" and "Background thread state" run their values and state
     with no editor open.
     The validator library stays graphics-free: `Validator/Editors.h`'s
     `EditorSupport` is injected, `{editors, windows, unavailableReason}`:
     the `HostedEditorFactory` every load of the job gets as
     `HostInfo::editors`, and an `EditorWindowFactory` that puts an `Editor`
     in a window of its own and owns both (`EditorWindow`, closed on
     destruction). `runJob(..., host, editors)` passes it to `TestContext`,
     whose `hasEditor()` is JUCE's `hasEditor()` for a hosted plugin (an AU
     always, AUGenericView standing in for a unit without a view; a VST3
     whose scan made a view; a CLAP plugin with `clap.gui`), and whose
     `showEditor()` makes the editor, shows it and pumps the loop 200 ms (on
     Linux too). Without support, `hasEditor()` logs "INFO: No editor is
     opened: <why>" once per test and answers false: a run that cannot show
     editors treats every plugin as one with none.
     Stressor supplies it from a new library, `StressorEditors`
     (`Tools/Stressor/Source/EditorWindows*.cpp`, the one part of the tool
     that links `MakeASoundHostedEditor` and eacp graphics; an `-Off.cpp`
     without them): `hostedEditors()` and an eacp `Window` per editor,
     opened and closed as `Apps/PluginHost` does (`setHost`, content view,
     `onAttached`; `onRemoved`, no host, window closed, editor destroyed),
     `showInactive` so the focus stays put, resized when the plugin asks.
     `Main.cpp` calls `chooseWindowSystem()` before the loop (X11 on Linux
     unless `EACP_WINDOW_SYSTEM` names one, as PluginHost) and hands
     `editorSupport()` to `runFromCommandLine`, which gives it to the
     validation worker (`runValidateWorkerIfRequested`) and to in-process
     runs (`SchedulerSettings::editors`). Editors open and close on the
     worker's message thread, inside the test body, which already runs
     there in eacp's loop (`runConsole`). Where no window can show,
     `editorSupport()` carries only why, and the run prints it once ("the
     editor tests open no editor: ..."): Linux headless, without
     `EACP_WINDOW_SYSTEM=x11` or without `DISPLAY`; Windows in session 0
     (`ProcessIdToSessionId`: a service, or the stock sshd, whose missing
     compositor would fail or hang an editor). Editor Automation and
     Background thread state set values (and an AU's state) from a
     background thread since (see "Done: the editor tests touch the plugin
     from a background thread" in phase 4), while the message thread pumps
     the event loop (10 ms slices with `syncEditorWithProcessor()`, as a
     host's UI timer), in which the editor draws and the plugin's
     asynchronous reaction runs.
     Suites: Validator 26 (two new: every editor test passes the VST3
     fixtures without editor support, and `--skip-gui-tests` leaves them
     out, one asked for anyway skipped, the locale test still run),
     ValidatorEditor 4 (`Tests/ValidatorEditorTests.cpp` and
     `ValidatorEditorCLAPTests.cpp`, in process with `StressorEditors`:
     every editor test opens the VST3 instrument's, the VST3 effect's and the
     CLAP instrument's editor and passes, and a whole run at 5; they skip
     where no window can show, or fail with `EACP_REQUIRE_DISPLAY=1`, and
     share `HostedEditorLock.cmake`'s lock), StressorTool 29 (the editor
     tests through the tool in all three run modes and left out by
     `--skip-gui-tests`; on macOS Apple's AUDelay's view opened in a
     worker). The existing self-test and tool helpers now pass
     `--skip-gui-tests` (`strictOptions()`, `quickArguments`): at 10 "Editor
     Automation" alone takes 10 s.
     Verified (CLAP on), built apart from "Plugin programs" above: macOS
     (MacBook, default build type) full ctest
     1702/1703, the one failure
     `Allocations/theVoiceProcessingCallbackThreadStaysOffTheHeap`, a device
     case, passing when rerun alone; the Validator, ValidatorEditor,
     ValidatorCLAP, ValidatorAU, ValidatorAllocation and StressorTool
     suites 78/78, and with the Scheduler and hosting suites (401 cases)
     three times over (`--repeat until-fail:3`). Linux (Fedora aarch64, gcc
     16, Release): full ctest under Xvfb (`EACP_WINDOW_SYSTEM=x11`)
     1403/1404, the one failure `Midi/aQueueNobodyDrainsOverflowsAndSaysSo`,
     passing three times rerun (a shared box under load); the validator
     suites with no display 72/72 (the windowed cases skip), and under Xvfb
     with `EACP_REQUIRE_DISPLAY=1` with the hosted editor suites 96/96, 113
     cases three times over; a unity build (`MAKEASOUND_CI_BUILD`) builds
     Stressor and every test batch holding the new files (one older
     batch failed there, fixed in the combined tree below). Windows (x64 MSVC, Release): full ctest
     1288/1288 in the desktop session (`ssh win-desktop`); in session 0
     (`ssh win`) the windowed cases skip and the editor tests pass with no
     editor, as designed. Stressor over this build's Gain and Synth, VST3
     and CLAP, seed 0x2a, passes on all three at 5 and 10 with and without
     `--skip-gui-tests` (macOS also per-plugin and in-process at 10), every
     editor test run (without "Plugin programs", one fewer per class than
     the combined counts below); the editors opened (Linux under Xvfb; with no display it says why and
     passes). "Editor DPI Awareness" switched the worker's thread (it was
     per-monitor aware). Durations: "Editor Automation" about 1.2 s at 5 and
     11 to 13 s above 5 on macOS and Linux, 16 s on Windows (its 10 ms
     slices round up to the 15.6 ms timer); "Background thread state"
     2.8 s.
   - Done (editor tests): `--timeout-ms` is a timeout without progress, and
     "Editor Automation" resets it every round, as pluginval does. In the
     login session (a LaunchAgent or a CI runner) its 10 ms slices took about
     30 ms, which put the whole test past the old 30 s limit. No broken
     fixture for the editor tests yet (an editor that fails to open the
     second time, or one that changes the locale when it opens): the clean
     fixtures and Gain and Synth pass, nothing proves a failure is caught. (Closed since: "Background thread state" and
     "Editor Automation" now touch the plugin from a background thread, as
     pluginval does; phase 4.) On macOS the windows are visible: a run on a
     desk machine flashes one per editor test (`EACP_HEADLESS=1` keeps them
     hidden there and on Windows; on Linux headless means no editor).
     `hasEditor()` for a VST3 trusts the scan's `hasEditor` (JUCE asks
     `createView` on the instance). Unverified: third-party plugins'
     editors, and AU editors of our own fixtures through the validator
     (only Apple's AUDelay through the tool, since the fixtures register in
     a test process alone).
   - With these, `list-tests` gives 14 core tests per class at strictness 5
     and 24 at 10 (15 and 25 on Windows, with "Editor DPI Awareness"), one
     more for a VST3 with "vst3 validator"; with `--skip-gui-tests`, 11 and
     19 (12 and 20 for a VST3).
   - Combined tree (programs and editor tests together; `Tests/CLAPGuiStub.h`'s
     `PluginDescription` qualified, so the unity batch beside
     `HostingPluginHostAppTests.cpp` builds). Verified (CLAP on): macOS
     (MacBook, default build type) full ctest 1715/1715; Linux (Fedora
     aarch64, gcc, Release) full ctest under Xvfb (`EACP_WINDOW_SYSTEM=x11`)
     1413/1413, the Validator, Stressor and Scheduler suites with no
     display 93/93, and a unity build (`MAKEASOUND_CI_BUILD`) builds
     everything; Windows (x64 MSVC, Release) full ctest 1297/1297 in the
     desktop session (`ssh win-desktop`). Stressor, seed 0x2a, over Gain,
     Synth and `HostFixturePrograms` as VST3 and CLAP passes on all three at
     5 and 10, with and without `--skip-gui-tests` (Linux under Xvfb, and the
     fixture at 5 with no display too), at the counts above (on Windows
     "Allocations during process" is among them but reported skipped).
4. The eacp UI (see "UI (eacp only)" above).
   - R1 (in progress): `Scheduler::cancel(reason)` and a re-entrancy guard in
     `poll()`.
   - R2: a pollable `Session` in `StressorCore`, with the CLI's `validate()`
     rebuilt over it; a pollable scanner; `--tests`; options to a command line.
   - R3: the `gui` mode scaffold.
   - R4: plugin selection (scan list, open file, drop, argument).
   - R5: the runs view (results, log, progress, Stop, strictness and options,
     repro), with graphics-free models tested in `MakeASoundTests`.
   - R4 and R5 (done; macOS only so far): `GuiModel` in `StressorCore`
     (`Source/GuiModel.h`), graphics-free, holds the scanned plugins and
     their filter, the selection, the runs (`GuiRun`, a `Session` each, its
     test rows and log), progress and status; `Source/UI/` only draws it.
     Scans run out of process, each target in its own worker (this binary),
     `scanJobCount()` at a time (the hardware concurrency, uncapped), polled
     by the window's 30 Hz timer. "Scan" and "Force scan" sweep the default
     folders through a `Hosting::ScanSession` into a plugin database (the
     app's `defaultPluginCachePath()`, loaded and listed at launch): Scan
     scans only what is new or changed (format stamps) and drops what is
     gone, Force scan clears it first. A folder picked, and the one plugin
     opened, dropped or given as `gui <path>`, go through two
     `TargetScanner`s beside the database. A run validates the selected class alone
     (`Session::limitToClass`). The options are a `PopupMenu` (seed, repeats,
     randomise, timeout, run mode, workers, skip editor tests) and a seed
     field. "Open plugin…" on macOS is an `NSOpenPanel` that picks bundles
     as they are (`PluginPicker-macOS.mm`). `StressorUI` links the core
     INTERFACE, so the interposers stay in the executable. Tested by
     `StressorGuiModel/*` (and its CLAP case over `HostFixturePair`).
   - Removed at the user's request: "vst3 validator", Steinberg's VST 3
     validator as an external job (phase 3), with everything that served
     it: `Tools/Stressor/VST3Validator.cmake` and its CPM fetch of the
     vst3sdk umbrella's `public.sdk`, the `vst3validator` executable built
     beside Stressor, `STRESSOR_VST3_VALIDATOR_NAME`, the scheduler's
     and session's job, `ExternalSelection::vst3Validator`,
     `--external vst3validator` (now rejected) and the name in `--tests`,
     `--disabled-tests` and `list-tests`, the help text, and its tests. An
     uncommitted follow-up never landed with it: `-cid <classId>` per
     class's job and the failed checks named in the FAILED line
     (`vst3ValidatorFailedChecks`). Only its unrelated part stays: the CLI's
     repro command and the reports' `command` quote each argument
     (`quoteArgument`). The vendored `vst3sdk-hosting` is untouched (the
     hosting library and the VST3 suites use it). The test counts above that
     add one for a VST3 no longer do; Stressor's one external is auval.
     (Restored since as an opt-in job, off by default: next entry.)
   - Done: "vst3 validator" back, opt-in. The job, `vst3ValidatorJob` and
     `judgeVST3Validator` (`Source/External.cpp`), the scheduler's and the
     session's unit, `ExternalSelection::vst3Validator` (now `false` by
     default), the name in `--tests`, `--disabled-tests` and `list-tests`,
     the help text and the tool's tests are restored as they were, with
     these differences: it runs only when asked for, through `--external`
     (`--external auval,vst3validator`, or `vst3validator` alone; "vst3
     validator" is accepted too) or by naming "vst3 validator" in `--tests`
     with no `--external`/`--no-external`; a plain run is unchanged (auval
     alone), and `argumentsFor` writes `--external` whenever the selection
     is not the default. The binary is built by the restored
     `Tools/Stressor/VST3Validator.cmake` (the same CPM fetch of the vst3sdk
     umbrella's `public.sdk` at the vendored tag, over `vst3sdk-hosting`;
     the trimmed vendored SDK still lacks the validator sources) only with
     the new `MAKEASOUND_BUILD_VST3_VALIDATOR`, OFF by default: the fetch is
     a network clone at configure time and the validator some fifty more
     files, for a job nobody runs by default. Asked for in a build without
     it, every VST3 reports "vst3 validator" skipped with "this Stressor was
     built without Steinberg's VST 3 validator (configure with
     -DMAKEASOUND_BUILD_VST3_VALIDATOR=ON)", and `list-tests` adds "not in
     this build". The rules are pluginval's, as before: VST3 only,
     strictness 5 and up, `-e` above 5, `-q` unless `--verbose`, passed iff
     it exits 0, an error when it cannot be launched, crashes or is killed
     at `externalTimeoutMs`; once per VST3 class the scan found, as before,
     each run over the whole module (`-cid` is still not passed). CI is unchanged
     (off). With it asked for, the test counts above add one for a VST3
     again.
   - Done: the editor tests touch the plugin from a background thread, as
     pluginval does. "Editor Automation" sets every parameter from a thread
     of its own (`onTestThread` in `Validator/EditorTests.cpp`), for 1 or
     10 s of rounds with a 10 ms sleep between them (`Validator/
     TimedRounds.h`), and "Background thread state" saves
     the state, sets the values and restores it from one, sleeping 2 s
     there; meanwhile the message thread pumps the event loop with
     `syncEditorWithProcessor()` every 10 ms. The hosting library's
     contract is relaxed to allow it (`HostedPlugin.h`), per format as
     JUCE's hosts behave: an AU's `setValue` is `AUParameterSet` on the
     calling thread and its `saveState`/`loadState` (ClassInfo) run there
     too; a VST3's `setValue` off the message thread calls nothing of the
     plugin: a per-parameter flag the processor's next block takes (offset
     0, latest value, allocation-free) and a call posted to the message
     thread (or the next `syncEditorWithProcessor()`) that tells the
     controller, as JUCE's `EditControllerParameterDispatcher` does, and its
     state stays on the message thread (the test waits on a call there, as
     pluginval's `callOnMessageThreadIfVST3`); a CLAP plugin is never
     called from that thread (the spec's thread rules): the value is
     flagged and the main-thread service (the instance's timer, or
     `syncEditorWithProcessor()`) queues it for the next block or flushes
     it while inactive, and its state stays on the main thread, so the
     CLAP path cannot be pluginval's. A state load drops a CLAP edit still
     flagged; a VST3 load tells the controller what is flagged first. Test
     names, levels and seeds are unchanged. Suites: `HostedVST3`,
     `HostedCLAP` and `HostedAU` each gained a case for an edit from
     another thread (the AU's also saves and loads there).
   - Stressor's default strictness is 10 (`defaultStrictness` in
     `ToolOptions.h`): the command line, `list-tests` and the window's
     popup, so the repro command and `argumentsFor` write
     `--strictness-level` only when it is not 10. 5 stays
     `Validator::Options`' own default. A plain run now adds the ten tests
     above 5: "Non-releasing audio processing", "Fuzz parameters", "Plugin
     state restoration" and "Editor stress" (6), "Parameters", "Parameter
     thread safety" and "Background thread state" (7), "Discrete parameter
     state restoration" and "Process called with a larger than prepared
     block size" (8), "Allocations during process" (9). And the stricter
     modes: subnormals fail "Automation" (from 6), "Editor Automation" runs
     1000 blocks, not 100 (from 6), two-state parameters take values
     between their states (from 8), and "Plugin state restoration" expects
     the state saved after a restore byte-identical (from 8).
   - R6: verification on macOS, Linux and Windows.
   - Afterwards: upstream the progress bar to eacp.
5. CI adoption.
   - Done: CI runs Stressor on every desktop lane: macOS (with auval),
     Windows, and Linux (with `--skip-gui-tests`).
   - Done: the old wrapper tool around third-party validators and its
     library are deleted. Stressor's auval job is its own
     (`Tools/Stressor/Source/External-macOS.cpp`).
   - Done: AAX validation is out of scope for now. The aaxval job, its worker
     mode, `--aax-tools`/`MAKEASOUND_AAX_TOOLS` and the DigiShell driver are
     removed, and an .aaxplugin is no longer a Stressor target. The AAX plugin
     format itself (building, its cases and allocation suites) is unchanged.
   - Done: the reports keep their format under neutral names: the JSON key
     `stressor_version`, the JUnit classname `stressor.validate`, and
     `Validator::toJsonReport`. `--validate <plugin>` stays only as an
     undocumented alias; the tests' names and strictness levels are
     unchanged.
