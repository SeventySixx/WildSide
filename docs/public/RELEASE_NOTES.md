# WildSide 0.6.0

First release: a native reimplementation of a 16-bit Mega Drive platform game, for Windows 10/11 and Linux (x86-64,
glibc 2.35 or later, e.g. Ubuntu 22.04).
You need a dump of your own cartridge (Kid Chameleon, USA / Europe); the package contains no game data.

## Start
- Windows: unpack the zip and run `wildside-setup.exe`.
- Linux: make the AppImage executable and start it, or unpack the tar.gz and run `./wildside`.

Then drop your ROM on the installer (also inside zip, rar, 7z or tar.gz) and press PLAY.

## What is in it
- The whole game, from the title to the ending, with the nine helmets, one or two players, music and sound.
- A menu (F1, or both sticks): video, audio, controls and key bindings, screen filters.
- Rewind (10 seconds), five save slots and an automatic one, controller vibration.

## Launchers
The packages include `recomplauncher.json` for RecompLauncher (not yet tried in the launcher).

## Known limits
- It is not identical to the original: the known differences are listed in `docs/public/DIFFERENCES.md`.
- On Linux it has only been tried under WSL: not yet on a real desktop, Steam Deck or with a controller.

## Licence
GPL-3.0-or-later, without warranty. Other people's software keeps its own licence (`licenses.md`).
This is a fan project, not affiliated with or endorsed by Sega or any other rights holder.
