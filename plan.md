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
  text log; `External/` wraps auval, aaxval (and later Steinberg's VST3
  validator) as jobs, reusing `MakeASoundPluginval`'s runners.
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
with `HostFixtureDependentState` as its clean twin), a crash
(`HostFixtureBrokenCrash`) and a hang (`HostFixtureBrokenHang`); a locale
change remains.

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

   Next (not started): the two parity tests, "Discrete parameter state
   restoration" and the "vst3 validator" job (Steinberg's SDK validator), see
   Parity below.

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
   - Parity: pluginval fails real plugins on two tests we lack. "Discrete
     parameter state restoration" (8: Pro-Q 3 and Pro-C 2 "MIDI CC", Serum 2
     "Bank") and its "vst3 validator" block, Steinberg's validator ("Scan
     Programs" on Pro-Q 3 and Pro-C 2: "Programlist 000 (id=0): No name"),
     the External job named in Architecture. Both before CI compares
     verdicts with pluginval.
   - `Scheduler.cpp` (the run loop) and `Discovery.cpp` (scan results) still
     poll with a 2 ms sleep: `WorkerPool` needs a blocking wait for activity
     (a line, an exit, a timeout).
   - The replay of "Plugin state" runs even when "Plugin state" is disabled
     (`--disabled-tests`). pluginval's instance then never held those values,
     so it fails a non-persisted parameter that we pass. Replay only when
     "Plugin state" runs too.
   - Open decision: an optional mode stricter than pluginval for state
     restoration, with fresh random values and non-persisted automatable
     parameters flagged rather than passed by the shared sequence.
   - Open decision: the default run mode. With the tests in milliseconds,
     per-plugin ties or beats per-test in every row but Serum 2 at 10;
     per-test keeps the crash isolation.
   - A worker that finishes all its tests and then crashes at exit is
     ignored: report it as a warning on that plugin, not a test failure.
   - `MSValidatorCore`'s scheduler and CLI are tested only through the built
     binary: add direct `Scheduler` unit tests (phase 3).
   - Unverified on Windows and Linux: Windows crash classification (NTSTATUS;
     `abort()` reads as exit 3), `killDescendants` through job objects,
     "Allocations during process" reporting skipped on Windows (no
     interposition); the Linux interposers, expected to work without an
     export list. aaxval has never run (no AAX tools here; never in CI).
   - `WorkerPool` gaps the validator may want: a per-line output cap (a
     flooding child grows memory without bound), per-group caps and
     priorities (one shared cap today), a graceful `requestStop` before the
     kill; POSIX `killDescendants` misses descendants that change process
     group.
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
