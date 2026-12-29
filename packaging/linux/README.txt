WildSide - a native reimplementation of a Mega Drive classic
(c) 2026 SeventySixx

This package contains no data from the original game. You need a dump of your own cartridge
(Kid Chameleon, USA / Europe). For x86-64 Linux with glibc 2.35 or later (Ubuntu 22.04 or equivalent).

AppImage: make it executable (chmod +x WildSide-*.AppImage) and start it.
tar.gz: unpack it anywhere you can write and start ./wildside

The first time, the installer opens: drag your ROM onto the window, or click it to browse (the ROM may be inside a
zip, rar, 7z or tar.gz), then press PLAY. In game, F1 (or both sticks pressed) opens the menu.

Saves and settings are in ~/.local/share/SeventySixx/WildSide. The converted game is in "data": in the unpacked folder
(tar.gz), or in that same folder of yours (AppImage). To install again with the AppImage, delete that "data" folder.

Copyright (C) 2026 SeventySixx. Free software under the GNU General Public License, version 3 or later (file
LICENSE), without any warranty. Source code: https://github.com/SeventySixx/WildSide
Other people's software keeps its own licence: licenses.md, the "licenses" folder and python/lib/python3.13.
