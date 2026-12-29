# ASIO

The `DeviceBackend` for `Backend::ASIO`, beside miniaudio. Built only on 64-bit Windows with `MAKEASOUND_ENABLE_ASIO`; without it `setBackend(Backend::ASIO)` returns `NOT_SUPPORTED`. It is never the default: a host asks for it with `setBackend`. Every header here is internal: `ASIO-Backend.h` brings in the SDK and `windows.h`.

- `ASIODeviceManager`: the backend itself, over the parts below.
- `DriverStream`: the buffers and callbacks of one driver.
- `SampleConversion`: one channel between a driver's sample type and float.
- `DriverRegistry`: the subkeys of `HKLM\SOFTWARE\ASIO`. Listing reads the registry and loads nothing. An entry with no name or a malformed `CLSID` is skipped.
- `DriverThread`: a single-threaded COM apartment with a message pump. It starts with the first piece of work and ends with its owner.
- `DriverHost`: at most one loaded driver, over a `DriverFactory` that the tests replace with a scripted `IASIO`.
- `DriverCapabilities`: what a loaded driver answers before any buffers exist.
- `BlockSizes`: the block sizes to offer for the range a driver reports.

## Devices

Each registered driver is one device, both input and output, under its registry name. Constructing a manager and listing devices load no driver, so one never opened reports stereo both ways and the standard rates. `start()` replaces that with what the driver says, which stays for the manager's lifetime, and raises `DevicesChanged` when it differs. Both defaults come from one driver.

## Streams

`start()` loads the driver, sets the sample rate only if it differs, creates the buffers and starts; `stop()` undoes all of it and leaves the driver unloaded. Both sides must name one driver (`INVALID_PARAMETER`), and a refused rate is `INVALID_PARAMETER` too. Channel counts are clamped to the driver's. The block size is the nearest one the driver allows, which may be its only one: `getStreamBlockSize()` says which.

ASIO's callbacks carry no user pointer, so the process has one stream: a second `start()` returns `INVALID_USE`. A block is always the size the buffers were created with.

## Recovery

The callbacks only set flags in `DriverRequests`. A watcher thread, started by the first stream, looks at them and at the last callback's time every `RecoveryTimings::watchInterval`, and gives a burst one more interval to finish.

- Reset, another block size, or a rate the driver was moved to from outside: the driver is unloaded, loaded and started again. The stream takes the new rate, the size the driver named, or its preferred size where that changed; otherwise it keeps its own. A rate report that matches the stream, as after our own change, is ignored.
- Other latencies: read again, nothing else.
- Resync: the next block reports a dropout, as for an overload. No reopen.
- No callback for `starvationTimeout`, as when the device is unplugged: reopened until the driver calls back.

The host hears `Stopped` once when the stream is lost and `Started` when the reopened one delivers its first block, which is `dirty`; `isRunning()` is false in between. Retries wait `shortestRetry`, doubled up to `longestRetry` until a stream has held for that long, so a driver that asks for a reset at every start is not reloaded in a tight loop. A failed `start()` is retried too, unless the config itself is at fault.

With `setAutoRecover(false)` a silent driver is left alone, and a request that needs a reopen stops the stream and raises `Stopped`. A `stop()`, `setBackend()` or `start()` wins over a reopen under way, but waits for the driver call it is in. While a modal control panel holds the driver thread, recovery waits for it to close.

## The driver thread

Every `IASIO` call but `outputReady`, creation and release included, happens on the driver thread, and the caller waits for it with no timeout. A driver that hangs, or opens a dialog in `init`, holds its caller for as long, so don't load one from the message thread.

Work is queued behind an event rather than posted as a window message, so a driver that pumps messages inside a call, as a modal dialog does, cannot have the next piece of work run inside it.

`init` gets a hidden window of the driver thread's own. A window of the host's would make a driver's `SendMessage` wait for a message thread that may be waiting for the driver.

## Capabilities

`canSampleRate` is asked about `standardSampleRates`. No clock and no latencies are ordinary answers before `createBuffers` and leave their fields empty; a failure in channels or buffer sizes fails the whole read, with the driver's own message. Driver text is in the system code page and comes back as UTF-8.

## Block sizes

The minimum is always listed, and the preferred size wherever it is in range. In between, a granularity of -1 doubles from the minimum, and a positive one is a step from it. Past 64 steps only the powers of two on a step are listed. A granularity of 0, or a negative one other than -1, adds just the maximum. Where the range itself makes no sense, the preferred size is the only one.
