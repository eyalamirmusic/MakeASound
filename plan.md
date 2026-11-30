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

A process per test (the default, settled by the phase 1 benchmark), a process per
plugin (the module loaded once, a fresh instance per test), and in process
(debugging). A per-plugin concurrency cap for plugins that hate parallel
instances.

## Performance

Jobs in parallel across plugins and tests; the external validators as concurrent
jobs (one aaxval `dsh` at a time); longest first, from recorded durations;
event-driven waits rather than sleeps; `--fail-fast` per plugin. Benchmarked
against pluginval on a few real plugins in phase 1, before the default mode was
fixed.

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
  hosted plugin sends out, and nothing longer can be sent in. A "MIDI out well formed" test must not read
  a dropped dump as the plugin's fault. Lifting the cap means an out-of-line
  arena per `MIDI::Buffer` (inline payload kept, longer dumps in a preallocated
  byte arena) rather than a larger fixed cap, which would grow every event.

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
all three platforms.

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
   - Benchmark (MacBook M5 Max, 18 cores; wall ms; pluginval 1.0.4, the one
     `MakeASoundPluginval` fetches, not the 2.0.0 we match, with
     `--skip-gui-tests`; MSValidator `--no-external`, same seed, rates and
     block sizes; one plugin per run):

     | plugin (strictness) | pluginval | in-process | per-plugin 1 | per-test 1 | per-test 8 | per-plugin 8 |
     | --- | --- | --- | --- | --- | --- | --- |
     | Gain (5) | 831 | 520 | 605 | 850 | 637 | 618 |
     | Gain (10) | 838 | 1428 | 1514 | 1987 | 1115 | 1530 |
     | Synth (5) | 835 | 522 | 649 | 896 | 664 | 622 |
     | Synth (10) | 3247 | 1463 | 1543 | 2048 | 1106 | 1536 |
     | Pro-Q 3 (5) | 949 | 636 | 750 | 1052 | 699 | 721 |
     | Pro-Q 3 (10) | 1190 | 1660 | 1780 | 2210 | 1195 | 1770 |
     | Pro-C 2 (5) | 814 | 598 | 727 | 1063 | 703 | 705 |
     | Pro-C 2 (10) | 821 | 1618 | 1716 | 2169 | 1160 | 1735 |
     | Serum 2, two classes (5) | 1853 | 2265 | 2484 | 3374 | 1117 | 1356 |
     | Serum 2, two classes (10) | 13913 | 4648 | 4860 | 6098 | 1669 | 2583 |

     All five in one MSValidator run, 8 workers: 1629 (per-test) and 1507
     (per-plugin) at 5, against 5282 for pluginval's five runs; 2742 and 2600
     at 10, against 20009. Spawn and module load cost 55 to 80 ms per job
     ((per-test 1 - in-process) / jobs), about 90 to 110 ms per per-plugin
     worker. pluginval runs about 20 tests at 10 to our 9, but its own
     per-test times ("Time taken to run test") are far below ours for the
     tests we share: our "Audio processing" takes about 390 ms and "Fuzz
     parameters" about 840 ms even on Gain, against pluginval's 2 to 200,
     because `TestContext::onAudioThread` waits for each burst of blocks in
     `runEventLoopUntil`, which wakes about every 25 ms (15 bursts in Audio
     processing, 32 in Fuzz); see the open items below. The small plugins
     (Gain, Pro-Q 3, Pro-C 2) about break even at 10 (1.1 to 1.2 s), where
     the spawn cost eats the parallelism; Serum 2 goes from 13.9 s to 1.7 s.
     Decision: per-test is the default run mode, with jobs = cores (clamped
     to 8): fastest in nearly every row, best isolation, and the gap to
     in-process is the spawn cost spread over the workers. Per-plugin stays
     for plugins with a costly module load or that resent parallel instances.

   **Findings and open issues after phase 1.**

   - Next: `TestContext::onAudioThread` should wake the event loop when the
     audio-thread work completes, not wait for `runEventLoopUntil`'s ~25 ms
     tick. About 1.2 s off every plugin's run at 10.
   - "Plugin state restoration" false positives on plugins pluginval passes:
     Pro-Q 3 "Band N Speakers", Pro-C 2 "MIDI CC", Serum 2 "Pitch Bend" and a
     macro, likely MIDI-mapping, dependent or non-persisted parameters. Match
     pluginval's semantics exactly (non-bypass automatable parameters only,
     ±0.1 tolerance, one `setState` first to sync) and add a fixture with a
     dependent parameter. Before CI relies on the test.
   - Re-run the benchmark against pluginval 2.0.0.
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
