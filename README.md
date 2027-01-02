<p align="center">
  <img src="images/logo.png" alt="WildSide" width="640">
</p>

<p align="center">
  <a href="https://recomplauncher.com/game/wildside"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="42"></picture></a>
<a href="https://quiverlauncher.com/apps/kid-chameleon-wildside">
  <img src="https://quiverlauncher.com/badges/available-on-quiver-compact.png" alt="Available on Quiver Launcher" height="42" />
</a>

</p>

# WildSide

WildSide is a native, cross-platform 2D platform engine inspired by the technical
characteristics of Sega Mega Drive / Genesis games, using *Kid Chameleon* as its
historical reference.

Written in C++20, WildSide is a **functional reimplementation**, not an emulator
or a static recompilation. The project aims to preserve the game and make it
accessible on modern PCs.

## Project status

WildSide is playable from the Sega logo to the ending, including:

- Title screen, options and gameplay demo.
- All levels, including their blocks, exits, enemies and bosses.
- All nine helmets and their unique abilities.
- Collectibles, lives and continues.
- Two-player mode, taking turns or both in the level at once.
- Level cards and bonus screens.
- Music and sound effects.

The engine is tested against the original game running in an emulator.
Validation includes initial level rendering, frame-by-frame comparisons of
scripted gameplay and extended play sessions, level exits, boss fights and
the ending.

Full behavioural accuracy has not yet been reached. Extended randomized
gameplay sessions can still diverge from the original, and some details
remain simplified or unimplemented.

Known differences and limitations are documented in
[DIFFERENCES.md](docs/public/DIFFERENCES.md).

## Coming soon

Already in the source, to be part of the next release:

- **New:** game hacks, in a "Hacks" tab of the menu (see below).
- **New:** saturation setting (F1, Video), below brightness and contrast.
- **Fix:** sound effects are heard on both sides (the landing in armour could come out of one ear only).
- **Fix:** walking up, walking down and sliding down a slope have their own animations, as in the original (convert
  your ROM again to get them).

### Game hacks

Optional changes to how the original plays, for one or two players. All are off by default, except the flash of a hit
creature, which moves there from the Game tab.

| Hack | What it does |
|---|---|
| Enemies flash when hit | Creatures light up for a moment when a blow lands. |
| Items never vanish | Diamonds and bonuses out of the boxes wait until they are taken. |
| Same mask increments life | The helmet already worn, taken again, adds a hit point (up to 10) for as long as it is worn. |
| Mirror mode | Levels and demos are seen left to right, with left and right swapped to match. |
| Jump hack | A double jump, or a moon jump. |
| Invincibility | Creatures, traps and hail do no harm; falls, crushing and the advancing wall still kill. |
| Infinite lives / time / diamonds | They do not run out. |
| Game speed | From 50 to 200%. Menus and sound keep their pace. |

## Features

In addition to the original gameplay, WildSide offers several features designed
for modern systems:

- Native Windows and Linux support.
- Keyboard and gamepad support.
- Customizable controls.
- Windowed and fullscreen modes.
- Two players taking turns, as in the original.
- Two-player co-op: both players in the level at the same time, with shared lives, clock and score.
- Widescreen (16:9), on by default.
- "Helmet help" in the pause menu.
- Optional flash on creatures as a blow lands.
- Rewind functionality with up to 10 seconds of gameplay history.
- Quick save and quick load.
- Five manual save slots and a dedicated autosave slot.
- Save previews with screenshots, dates and timestamps.
- Optional autosave on reaching a new level.
- Configurable video and audio settings.
- Customizable screen filters and shaders.
- Controller vibration and adjustable analog stick dead zones.

## Installation

WildSide is available for:

- **Windows:** Windows 10 / 11 (64-bit).
- **Linux:** x86-64 with glibc 2.35 or later (e.g. Ubuntu 22.04).

Release packages include all required components. You only need to provide
your own legally obtained ROM dump of *Kid Chameleon* (USA / Europe).

### Windows

1. Download and extract the Windows release package.
2. Run `wildside-setup.exe`.
3. Drag and drop your ROM onto the installer, or browse for it.
4. Wait for the conversion to complete.
5. Select **PLAY**.

Once installed, launch WildSide directly without repeating the conversion.

### Linux

Either make the AppImage executable and launch it, or extract the `.tar.gz`
release package and run:

```bash
./wildside
```

Follow the installer instructions to select and convert your ROM.

The installer also supports ROMs contained in `.zip`, `.rar`, `.7z` and
`.tar.gz` archives.

> **Note:** Linux release packages have currently only been tested under WSL.

### RecompLauncher

The packages carry a `recomplauncher.json`, so that [RecompLauncher](https://recomplauncher.com) can convert your ROM,
start the game and back up its saves. When it starts WildSide, the converted game, settings and saves stay in the
folder the launcher gives it. This has not yet been tried in the launcher itself.

## Controls

### Default bindings


| Action | Keyboard | Gamepad |
|---|---|---|
| Move / Crouch | Arrow keys | D-pad / Left stick |
| Jump | Z / Space | A |
| Run | X | X |
| Helmet ability | C | B |
| Diamond power | hold Run, press Pause | hold X, press Start |
| Pause | Enter | Start |
| Rewind (hold) | Backspace | L1 |
| Quick save | F5 | Unassigned |
| Quick load | F9 | Unassigned |
| WildSide menu | F1 | L3 + R3 |
| Toggle fullscreen | Alt + Enter | — |
| Quit | Esc | — |

Most controls can be customized from the WildSide menu.
`Esc` and `Alt + Enter` are fixed shortcuts, while `F1` and `L3 + R3`
always provide access to the WildSide menu.

The original game's six-button control modes are replaced by individually
configurable keyboard and gamepad bindings.

## Helmet help

"Helmet help" in the pause menu shows what each helmet found so far does, with your keys and buttons.

## WildSide menu

The WildSide menu pauses the game and provides access to settings, save states
and additional features through six tabs.

### Game

- Resume the game.
- Save and load game states.
- Select one of five manual save slots or the dedicated autosave slot.
- Preview saved games with a screenshot, date and time.
- Enable or disable the automatic save made on reaching a new level (not on starting a game or after a death).
- Co-op difficulty, for two playing at once.
- Return to the title screen.
- Quit the game.

Autosave is enabled by default.

If quick save is triggered while the autosave slot is selected, the menu
opens and prompts the player to select a manual save slot.

### Video

- Display size and aspect ratio.
- Widescreen (16:9): more of the level on either side. On by default (F1, Video turns it off); with it on, enemies are active over the whole wider view.
- Image smoothing.
- Brightness, contrast and saturation.

### Audio

- Separate volumes for music and sound effects.

### Controls

- Always-run option.
- Two-controller configuration.
- Analog stick dead zone.
- Controller vibration.
- Custom keyboard and gamepad bindings.
- Restore default bindings.

### Shaders

Screen filters and shaders can be individually enabled, configured and reordered.

- Enable or disable individual filters.
- Change their rendering order.
- Adjust filter-specific options.
- Adjust menu transparency to preview changes in real time.

The two edge-smoothing filters are mutually exclusive and grouped under
the same position in the rendering order.

All filters are disabled by default.

### Hacks

Changes to how the original behaves, for one or two players.

- Enemies flash when hit (on by default).
- Items never vanish: diamonds and bonuses out of the boxes wait until they are taken.
- Same mask increments life: the helmet already worn, picked up again, refills the hit points and adds one, up to 10;
  the added ones go with another helmet or a death.
- Mirror mode: the levels are seen left to right, and left and right on the pad go with them. The demos too.
- Jump hack: a double jump, or a moon jump (twice as high and slower to come down).
- Invincibility: creatures, traps and hail take nothing; falls, crushing and the advancing wall still kill.
- Infinite lives.
- Infinite time.
- Infinite diamonds (the counter stays full, so the diamond power is always its stronger form).
- Game speed: from 50 to 200%, in steps of 25. Menus and sound keep their pace.

All but the first are off by default.

### Menu navigation

The menu supports mouse, keyboard and gamepad navigation. Of the gamepads, only the first player's opens and
navigates it.

| Action | Keyboard | Gamepad |
|---|---|---|
| Navigate | Arrow keys | D-pad / Left stick |
| Confirm | Enter | A |
| Back | Esc | B |
| Switch tabs | Q / E | LB / RB |
| Reorder shaders | R / F | X / Y |

Tabs can also be selected using left and right while the tab bar is focused.
Focus returns to the tab bar whenever the menu is opened or a tab is changed.

### Configuration and saved games

Settings and saved games are stored in the user's application data directory.

On Windows:

```text
%APPDATA%\SeventySixx\WildSide\
├── wildside.cfg
└── saves/
```

## Building from source

### Requirements

- CMake 3.25 or later.
- A C++20-compatible compiler (Clang or GCC).
- Ninja (recommended).
- SDL 3.4 or later.
- Python 3 for ROM conversion.

SDL is not required when building the test suite only.

The installer's archive-handling libraries are downloaded automatically by
CMake. The `ymfm` FM synthesis library is included in `third_party/ymfm`.

### Build

```bash
cmake --preset default
cmake --build --preset default
ctest --preset default
```

To build and run the tests without SDL:

```bash
cmake --preset tests-only
cmake --build --preset tests-only
ctest --preset tests-only
```

If SDL3 is not found, specify its location using
`-DCMAKE_PREFIX_PATH=<path to SDL3>` or create a local
`CMakeUserPresets.json` file.

Local user presets are excluded from version control.

### Asset conversion

Before running a local build, convert your own ROM using the provided tools:

```bash
python -I -B tools/convert_levels.py "<your rom>"
```

Once the conversion is complete, launch WildSide directly into the first level:

```bash
wildside --level assets_generated/wsl/level_00.wsl
```

Repeat the conversion after updating the conversion tools when necessary.

### Building release packages

| Platform | Build script |
|---|---|
| Windows | `tools/make_release.ps1` |
| Linux | `tools/linux/build_release.sh` |

The Windows release script uses SDL, licence files and an embeddable Python
distribution from the `../toolchain` directory.

For Linux, run `tools/linux/setup_env.sh` once before building the release
package. These scripts are intended for Debian, Ubuntu or WSL and require
root privileges.

### Continuous integration

The GitHub Actions workflow in
[.github/workflows/ci.yml](.github/workflows/ci.yml) builds both Windows
and Linux release packages.

The workflow can be triggered manually or by pushing a `v*` tag.
Tagged builds also create a draft GitHub release.

## Command-line options

WildSide provides command-line options for development, testing and debugging.

| Option | Description |
|---|---|
| `--level <file.wsl>` | Load a specific level |
| `--scale <N>` | Set the display scale |
| `--fullscreen` | Start in fullscreen mode |
| `--intro` | Start the introduction |
| `--round <N>` | Select a round |
| `--ending` | Start the ending sequence |
| `--helmet <1..9>` | Select a helmet |
| `--diamonds <N>` | Set the number of diamonds |
| `--lives <N>` | Set the number of lives |
| `--frames <N>` | Run for a specified number of frames |
| `--replay` | Enable replay mode |
| `--dump <out.ppm>` | Export a screenshot |
| `--script "buttons count; ..."` | Execute a scripted input sequence |
| `--shots <folder>` | Set the screenshot output directory |
| `--every <N>` | Set the screenshot capture interval |

Frame-limited runs can also be used to generate state hashes for automated
validation and regression testing.

## Documentation

Additional technical documentation is available in `docs/public/`.

| Document | Description |
|---|---|
| [ARCHITECTURE.md](docs/public/ARCHITECTURE.md) | Engine architecture and structure |
| [RESEARCH.md](docs/public/RESEARCH.md) | Technical research and findings |
| [ROADMAP.md](docs/public/ROADMAP.md) | Project roadmap and planned development |
| [DECISIONS.md](docs/public/DECISIONS.md) | Technical and architectural decisions |
| [FORMAT.md](docs/public/FORMAT.md) | Internal data and file formats |
| [TOOLS.md](docs/public/TOOLS.md) | Conversion and development tools |
| [DIFFERENCES.md](docs/public/DIFFERENCES.md) | Known differences from the original game |

## Respect copyright

**Kid Chameleon** was developed by Sega Technical Institute and published by
Sega in 1992 for the Sega Mega Drive / Genesis. The game and all associated
intellectual property rights belong to their respective rights holders.

WildSide is an unofficial fan-made preservation project. It is not affiliated
with, endorsed by or sponsored by Sega. **Kid Chameleon**, **Sega**,
**Mega Drive**, **Genesis** and other names and trademarks belong to their
respective owners and are used solely for identification and compatibility
purposes.

WildSide does not include the original game, its ROM image, source code,
graphics, sprites, level data, music or sound effects. You must provide your
own legally obtained ROM dump of Kid Chameleon for the Sega Mega Drive /
Genesis (USA / Europe).

Game data and assets extracted or generated locally from your ROM are intended
for personal use only. Do not share, upload or distribute them.

Issues, pull requests or discussions containing ROM images, assets extracted
from the original game or links to pirated copies will be removed.

Please respect the copyright laws of your country. The legality of creating
a personal backup of a cartridge you own varies by jurisdiction. It is your
responsibility to comply with applicable laws.

**Piracy of any kind is neither accepted, encouraged nor condoned.**

## Licence

Copyright © 2026 SeventySixx

WildSide is licensed under the **GNU General Public License, version 3
or later (GPL-3.0-or-later)**.

This licence applies to the project's own source code and documentation,
not to any proprietary content obtained from the user's ROM.

The software is provided without warranty. See [LICENSE](LICENSE) for
the full licence text.

Third-party components retain their respective licences.
A complete list of third-party licences and notices is available in
[licenses.md](licenses.md).