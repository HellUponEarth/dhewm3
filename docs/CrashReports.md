<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Crash reports

When the game crashes, stops with an error, freezes or simply vanishes, Windows builds write a report to
`CrashReports` next to `dhewm3.exe`, one folder each, for example
`CrashReports\2026-12-25_06-29-40_crash`. If that folder can't be written, `%LOCALAPPDATA%\dhewm3\CrashReports`
is used. Open `report.html`.

**Reports stay on the computer. The game never sends them anywhere.** They list the running programs and hold
pictures of the game, so look through one before passing it on.

| File | Content |
|---|---|
| `report.html` | everything on one page, with the pictures |
| `report.txt` | the same as text |
| `screen_1..3.png` | the last pictures the game drew, at most 960x540, up to 1/4 s apart |
| `dhewm3log.txt` | the last 256 KB of the log, up to the last line before the crash |
| `settings.cfg` | the saved settings (lines with "password" are left out) |
| `crash.dmp` | for Visual Studio or WinDbg: all threads, their stacks and the memory they point to |

A report takes a few MB. The newest 10 are kept, older ones are deleted; a folder that you put files of your own
into only loses ours.

## What is in it

- **What happened**: the kind of crash, the module and function, the address, and the screen, model or material
  the thread was working on. Two threads that crash at the same moment are both listed.
- **Was something else in the way?**: plain sentences, for example memory or video memory that ran out, a hot or
  throttled graphics card, a driver reset, another program that used much of the CPU, the graphics card or the
  disk, a drive that stopped answering, and overlays that are loaded into the game.
- **The game**: level, position, last commands and files, frame times, long stutters and what they were spent on.
- **Hardware**: a table with a line every 2 seconds up to the crash: CPU, memory, graphics card load, video memory,
  temperature, clock, power, disk.
- **Background apps**, by CPU, graphics card, memory and disk use.
- **What Windows wrote** into its event logs: driver resets, hardware errors, drives that failed or took more
  than 30 seconds to answer, application errors.
- **Call stacks** of all named threads, with the registers of the crashed ones.

## Settings

| Cvar | Default | |
|---|---|---|
| `com_crashReport` | 1 | 0 switches everything off, including the second process; 1 needs a restart after that |
| `com_crashReportShots` | 4 | pictures per second kept in memory, 0 = none |
| `com_crashReportKeep` | 10 | reports to keep |
| `com_crashReportFreeze` | 20 | seconds without a frame that count as a freeze (three times that while loading), 0 = never |
| `com_crashReportHitch` | 150 | frames that take this many milliseconds are listed, 0 = none |
| `com_crashReportDialog` | 1 | say where the report is after a crash |

`crashReport some note` in the console writes a report of the running game, for example after a bad stutter.
The game stands still meanwhile. `crash` crashes the game on purpose.

## How it works

A program that just crashed can't be trusted to write its own report, and some crashes end it without running any
more of its code. So the game starts a second `dhewm3.exe`, the watcher (`sys/win32/win_crash.cpp`). It has no
window, runs at a lower priority, reads the hardware every 2 seconds and otherwise waits. The game leaves notes in
memory they share (`sys/crash_public.h`, filled in by `framework/CrashReport.cpp`). When the game asks for a report
or ends without a clean exit, the watcher writes it; then it ends too.

- Readings come from what Windows and the graphics driver bring along (performance counters, `nvml.dll`, event
  logs). They are loaded at run time, and whatever is missing is left out of the report. Temperature, power and
  clocks need an NVIDIA card.
- Function names need the `.pdb` files next to the executable and the game DLLs. Release builds with MSVC write them
  now. That only changes linker options, so nothing has to be recompiled for it.
- To name what new code works on, put `idCrashNote note( CRASH_NOTE_MATERIAL, name );` into its block. It costs two
  stores; the name must live as long as the block. New threads call `CrashReport_InitThread( "name" )`.
- On Windows a thread of its own writes `dhewm3log.txt` (`sys/LogFile.cpp`), so a drive that hangs can't stop the
  game. While it hangs, up to 4 MB of log wait in memory.
- Linux and macOS print a backtrace as before and write no report.
