# WildSide 0.6.0

The first release of WildSide, a native reimplementation in C++20 of a 16-bit Mega Drive platform game, *Kid
Chameleon*, for modern Windows and Linux. It is neither an emulator nor a static recompilation.

**The packages contain no game data.** You need a dump of your own cartridge (USA / Europe).

## Downloads

| System | File |
|---|---|
| Windows 10 / 11, 64-bit | `WildSide-v0.6.0-Windows-x64.zip` |
| Linux x86-64, glibc 2.35 or later | `WildSide-v0.6.0-Linux-x64.AppImage` |
| Linux, unpacked folder | `WildSide-v0.6.0-Linux-x64.tar.gz` |

## Getting started

1. Windows: unpack the zip and run `wildside-setup.exe`. Linux: make the AppImage executable
   (`chmod +x WildSide-*.AppImage`) and start it, or unpack the `.tar.gz` and run `./wildside`.
2. Drop your ROM on the installer, or click it to browse. It may be inside a zip, rar, 7z or tar.gz.
3. When the conversion is done, press **PLAY**.

In game, **F1** (or both sticks pressed) opens the WildSide menu.

## What is in it

- The whole game, from the Sega logo to the ending: all levels, enemies and bosses, the nine helmets and their powers,
  lives and continues, one or two players, level cards and bonus screens, music and sound effects.
- Rewind: hold Backspace or L1 to go back up to 10 seconds.
- Quick save and load, five save slots and an automatic one, each with a picture, date and time.
- Rebindable keyboard and controller, always-run option, stick dead zone, vibration.
- Screen filters (CRT, scanlines, composite video, edge smoothing and more), brightness, contrast, volume.
- A `recomplauncher.json` for [RecompLauncher](https://recomplauncher.com).

## Known limits

- It is not identical to the original: long random games still drift apart, and some details are simplified or missing.
  The list is in
  [DIFFERENCES.md](https://github.com/SeventySixx/WildSide/blob/v0.6.0/docs/public/DIFFERENCES.md).
- On Linux it has only been tried under WSL: not yet on a real desktop, on a Steam Deck or with a controller.
- The RecompLauncher integration has not yet been tried in the launcher itself.

## Saves and settings

On Windows in `%APPDATA%\SeventySixx\WildSide`, on Linux in `~/.local/share/SeventySixx/WildSide`. Started by
RecompLauncher, they stay in the folder it gives the game.

## Licence

Copyright (C) 2026 SeventySixx. GPL-3.0-or-later, without warranty. Other people's software keeps its own licence
(`licenses.md`).

WildSide is an unofficial fan-made preservation project, not affiliated with, endorsed or sponsored by Sega or any
other rights holder.
