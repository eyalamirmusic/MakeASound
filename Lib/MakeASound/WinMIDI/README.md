# WinMM backend

WinMM ships with every supported Windows, so `isAvailable()` is always true; a machine with no interface enumerates nothing. It has no virtual endpoints (Windows MIDI Services does, and would be a second Windows backend), no hotplug notification and no loop thread of its own.

## Ports and notifications

A port's name is `szPname` as UTF-8 with the port number appended, and that name is also its whole identity: two interfaces of one model carry the same `szPname`, and WinMM offers nothing else to tell them apart. A replug that reorders the list therefore renumbers the ports after it.

`PortAdded` and `PortRemoved` are diffed out of each enumeration against the ids the previous one saw. The baseline is taken at construction, so a manager announces what changed after it came up, not what was already plugged in. The input flags are published in the same scan. All of it runs on the host thread that enumerates: WinMM's callback may call almost nothing, `drainMessages()` belongs to the audio thread, and a timer thread would notify a host that never asked. The known ids are updated before anything is raised, so a host may enumerate from inside its notification callback.

## Input

WinMM stamps messages in whole milliseconds from `midiInStart`, which is the resolution an arrival has here. `startTime` is read just before `midiInStart`, since the first message can arrive before the call returns.

Each input keeps a ring of four 1 KiB SysEx buffers. The callback re-arms each one as soon as WinMM hands it back, and a dump longer than one buffer spills into the next, so the parser sees it whole. A failed buffer is left to the parser's recovery: it abandons the dump at the next status byte or when its timeout runs out.

## Output

`sysExOut` is sized once at open and is the outgoing SysEx limit: a longer dump is refused rather than allocated for. `midiOutUnprepareHeader` answers `MIDIERR_STILLPLAYING` until the dump is on the wire, which keeps a SysEx send synchronous and the buffer safe to refill, but blocks for as long as the port takes.

Closing an output does not call `midiOutReset`, which would send all-notes-off and reset-all-controllers on every channel.

`MMSYSERR_ALLOCATED` and `MMSYSERR_HANDLEBUSY` (another application has the port) map to `INVALID_USE`, the nearest the shared enum has to "busy".
