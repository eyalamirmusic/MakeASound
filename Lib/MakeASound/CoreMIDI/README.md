# Core MIDI backend

## The notify loop

Core MIDI delivers notifications on the run loop that was current when the process created its first MIDI client, and keeps that pin even after the thread is gone: a second manager built after the first had died would hear nothing. So the loop belongs to the process, not to a manager. `NotifyLoop` is one thread, started on first use and left running. A manager's client is created and disposed on it, and its notify block and flag sweep run there, so hotplug works in a command-line tool too, with no run loop of the app's. Everything else Core MIDI owns (a port connect or disconnect, a virtual endpoint's creation or disposal) runs on whichever thread called for it.

Where another library created its client first, the pin is theirs and notifications land on that loop; both notification paths still carry them. The notify block then runs unserialised against this manager's teardown, so it holds a `NotifyGate` rather than a pointer: the destructor clears `owner` under the gate's mutex, and a notification already inside finishes before that returns.

The loop also holds one client of its own for the life of the process. The iOS simulator's MIDIServer exits a few seconds after its last client is disposed, and the process's Core MIDI never reconnects: every later `MIDIClientCreate` fails. With the keep-alive client, managers can come and go.

`sweepTimer` runs `publishInputFlags()` on the loop thread every 0.1 s, so a host that stopped draining gets a few notifications a second, not one per dropped message. A dummy run loop source keeps the loop from returning when no manager's timer exists, and the loop is re-entered whenever anything in the process calls `CFRunLoopStop` on it. The `NotifyLoop` singleton is immortal, so it outlives every client, static destruction included.

The MIDI server launches on demand and quits after its last client goes, refusing clients while it restarts. Creating a client is retried for two seconds before the failure stands.

Teardown order matters: a manager closes its `NotifyGate` first, then disposes its ports, then its client; an input disposes its Core MIDI endpoint before its own storage goes.

## Timestamps

`mach_absolute_time` stops while the machine sleeps; `steady_clock` (`CLOCK_MONOTONIC_RAW`) does not. `ClockAnchor` measures the offset between them with one read of each per packet list, rather than assuming it is zero or caching it, so no sleep can put a packet hours in the past. A stamp of 0 means "now" to Core MIDI.

## Ports and sending

A port's identity is `kMIDIPropertyUniqueID`, the only one that survives a replug. Its name is `kMIDIPropertyDisplayName`, falling back to "device name + endpoint name".

An input is either a system source connected to the shared input port, or a virtual destination with its own receive block. An output is either a destination (sent with `MIDISend`) or a virtual source (`MIDIReceived`). Virtual inputs get negative ids, which never collide with registry slots.

A send builds its packet list in a `PacketListBuffer` on the stack: 4 KiB, aligned as `MIDIPacketList` must be on ARM, and deliberately not zeroed. A longer dump goes out as a run of lists, so nothing reaches the heap and no asynchronous send outlives the call. Sends are stamped with `mach_absolute_time()`, not 0, so the message keeps its timestamp through Core MIDI.

`kMIDINotPermitted` (the simulator, or a sandbox without the entitlement, refusing a virtual endpoint) maps to `INVALID_USE`.
