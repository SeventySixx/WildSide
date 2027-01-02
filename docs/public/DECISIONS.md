# Decisions

Format: ID — decision — why — status.

- **D1** — Functional reimplementation in C++20; no emulation of 68000/Z80/VDP/YM2612/SN76489 unless an
  isolated compatibility component is justified in writing. — User requirement. — Approved.
- **D2** — Module split core/sim/render/platform (+ later data/audio/game), static libraries, `sim`
  independent from render/SDL. — Testability and determinism. — Approved 2026-12-20.
- **D3** — Fixed 60 Hz timestep, 16.16 fixed-point, xorshift32 RNG, FNV-1a state hashing; golden hashes
  as regression oracle. — Determinism. — Approved.
- **D4** — Indexed 8-bit framebuffer (64-colour palette = 4×16) rendered in software, uploaded as RGBA
  texture; default 320×224, configurable; SDL integer-scale presentation. — Pixel-perfect, palette
  effects possible. — Approved.
- **D5** — SDL3 is the only third-party dependency, found with `find_package(SDL3 CONFIG)`; not vendored.
  Local paths live in git-ignored `CMakeUserPresets.json`. — Minimal deps. — Approved. (Since D14 the FM synthesis of
  ymfm is vendored as well.)
- **D6** — Toolchain on this machine: llvm-mingw clang + Ninja. MSVC not used. — Already installed. — Approved.
- **D7** — Tests use a tiny in-repo runner instead of a framework. — No extra dependency. — Revisit if it hurts.
- **D8** — Palette 3-bit→8-bit conversion is linear (`v*255/7`). Real hardware levels differ slightly. —
  Simplicity. — Assumption, UNVERIFIED; revisit in Phase 2.
- **D9** — The ROM stays outside the repo; `tools/check_no_rom.py` + `.gitignore` guard against accidents. — Legal rule.
- **D10** — Converter + own level format (`.wsl`): tools read the user's ROM and write `assets_generated/`; the engine reads only
  its own format. — Engine stays independent of the original, testable with invented data. — Approved 2026-12-21.
- **D11** — Slopes are 45 degrees, corner to corner; collision classes 1 and 3 are treated as empty, 7 as solid, hidden blocks
  as not solid. — The slope shape and class 7 were later verified in the code (RESEARCH.md, "Slope shape"); the rest is still
  an assumption.

## D12: enemies are C++ state machines (2026-12-21, chosen by the user)
Each original enemy type is rewritten as readable C++ (`sim/enemies.cpp`), with its numbers in the level file (`ENMY`).
Rejected: an interpreter for data-described enemy scripts (more uniform, much more work before anything moves).

## D13: pick-ups, counters and game flow (2026-12-22, taken by the assistant under the user's standing delegation)
- Pick-ups are `World::items` (src/sim/items.cpp), part of the deterministic state and of the hash when present. The helmet, diamonds,
  lives and score live in `World` and survive level changes; a death costs a life and the helmet (as in the original).
- The game flow (title, play, game over) is app-level state in `platform/sdl_app.cpp`, not simulation state: the simulation only
  reports `World::game_over`. Runs with `--frames` skip the title screen so headless checks stay unchanged.
- Sound: the simulation sets `World::events` (not hashed); the platform layer turns them into synthesised beeps on an SDL audio
  stream. No sound from the original is used or extracted; an event that finds no audio device is silent. (Superseded by D14;
  the beeps remain when there is no `sound.wsa`.)
- Text is a built-in 3x5 pixel font (`render/text.cpp`); no font files.

## D14: the sound is rewritten, the FM chip comes from ymfm (2026-12-23, chosen by the user)
A sequencer of our own in `src/audio` is to play the four sound banks that the converter takes from the user's ROM, on the
two chips of the console. The YM2612 is synthesised by ymfm (BSD 3-Clause, the needed files copied to `third_party/ymfm`),
the SN76489 by our own few lines. The simulation does not depend on audio.
Rejected: running the original Z80 program on an emulated processor (emulation); playing recordings made by the user.

## D15: the F1 menu (2026-12-27, asked for by the user; the technical choices are the assistant's)
A screen of the port's own over the game, which waits meanwhile. State, input rules and drawing are in `render/menu.cpp`,
free of SDL and covered by the unit tests; `platform` feeds it and carries out the settings. The logo is `images/logo.png`,
loaded with SDL's own PNG reader and drawn at window resolution. The "Hacks" tab (asked for by the user; the old
empty "Mods" place) holds the settings that change how the original behaves; there is no mod system.
Its lettering is its own 10x14 font (`render/menu_font.cpp`) on a picture twice the game's size.

## D16: screen filters, rewind, saved games (2026-12-28, asked for by the user; the technical choices are the assistant's)
- `libs/retrofx` and `libs/rewindfx` are copied from another project of the same author (MIT). One change: retrofx's
  CMake file builds the SDL part only when SDL is there, so the tests-only build still has the list of filters.
- The window now uses SDL's `gpu` renderer, needed by the filters, and falls back to the default one without it.
- A state of play (`sim/snapshot.cpp`) is the `World` plus the parts of the `Level` that play changes. Its field lists are
  structured bindings, so a new member stops the build until it is listed. The rewind keeps 600 of them in memory; a save
  file holds one (two in a game of two) with a version number and a checksum. Old saves are refused, not converted.
- Loading reads the level again from its converted file and puts the state over it.
- Rewind goes back two frames for each frame held, as the library's picture and sound are made for. When the ten seconds
  are used up the game goes on even with the key held.
- Vibration (`platform/rumble.hpp`) follows the world's sound events; it is outside the simulation.

The smoothers, Scale2x and xBR level 4 (Hyllian, MIT), are always the first two filters of the chain and one at most
is on: they compare the game's own pixels, which are gone once another filter has enlarged the picture. (Changes to the
copied library: held places, filters of several passes, a copy of pictures that have no GPU texture.) Shaders are
compiled with Microsoft's DXC, kept in `<PROJECT_ROOT>/toolchain/dxc`.

## D17 - Installer: a window of our own, the Python converter shipped with it, libarchive (2026-12-29)

`wildside-setup` takes the player's ROM (drop or file dialog, also inside zip, rar, 7z, tar.*), and runs
`tools/convert_levels.py` with the official embeddable Python shipped beside it: the converter stays the single
description of the original's formats. New dependencies, approved by the user: libarchive with zlib, bzip2 and xz
(static, only in the installer) and CPython (only in the release package). The converted files go to `data/` beside the
game, which `wildside` started without arguments plays. `tools/make_release.ps1` builds and packs the release.

## D18 - Licence: GPL-3.0-or-later (2026-12-30)

Chosen by the user, copyright SeventySixx: whoever distributes a changed version publishes its source. It covers the
project's code and documents only, not anything read from a ROM. `libs/retrofx` and `third_party/` keep their licences.

## D19 - RecompLauncher (2026-12-30)

`packaging/recomplauncher.json` goes in every package (and at the root of the AppImage). The preparation step is
`wildside-setup --prepare <rom>`: no window, `progress` lines, `wrong-input game` for a wrong file. When
`RECOMPLAUNCHER_DATA` is set, everything written goes under it. Package names follow what the launcher reads:
`WildSide-v<version>-Windows-x64.zip`, `-Linux-x64.AppImage` / `.tar.gz`. No launcher-side settings are declared.

## D20 - Co-op: two players in one level (approved 2026-12-31, being built)

Chosen on the title screen, beside the game of two taking turns. Each has their own diamonds (changed 2027-01-01; they were shared). Shared: time, score, lives (six at the start and after a continue, not three), one camera
(a player left behind returns in a bubble; one who falls is seen to die and returns in it from above, four seconds later). Against the bosses two have more to do:
the heads take 30 or 45 blows each in place of 20 or 30, and each eye of the last boss four in place of three (49 blows
in all). Creatures have a setting of their own, "co-op difficulty" (hard by default, changeable while playing): on hard
each takes one blow more, absorbed (shown by the flash of a hit, when that is on) with half a second in which nothing reaches it, and one in four (drawn as it
is made, never one already in the picture as a level starts) moves one pace faster among the three its type has. The pace is raised only while the creature acts, so the setting is not part of the game's
state or of saved games. Each has their own helmet and health. A helmet box gives two helmets, to the
sides, each in its player's colour and taken only by them. Either player reaching an exit or flag takes both. The second
player is told apart by colour; with one controller they play on the keyboard.

In the code `World` is a `Player` (who is being run) plus a `Match` (what both share): the second player is kept aside
and exchanged with the first to be run, so the rules written for one player serve both, and a game of one is untouched.

Saves (asked for by the user, 2026-12-31): games of two at once have their own set of slots, `saves/two/`, the automatic
one included; games of one and of two in turn keep the set of 0.6.0. A save with two is version 2 of the file (version 1
followed by the second player's state); the others are still written as version 1.

## D21 - Converted data carries a version (2026-12-31)

`DATA_VERSION` in `tools/convert_levels.py` is written to `data/data.ver`; the build reads it from that line. A game
started on older (or unnumbered) data opens the installer, which asks for the ROM again and still offers PLAY. Raise
it whenever a change to the converter alters the files.

## D22 - Choosing the controls of two at once (asked for by the user, 2026-12-31)

Between the title and the game. The picture is the story's scene of the kid leaning on the boxes, mirrored about them,
the one on the right in the second player's colours; `tools/md_select.py` composes it from the user's ROM into
`select.wsi` (the format of intro.wsi), with the story's letters. It fades in, after one second a veil that halves its light, a second
later the words and the controllers. Each device has three places (left, middle, right) and the game starts only with
one on each side: a device on a side of its own is offered "press start when ready", start, jump or run turns it into OK, and with
both OK the game starts (moving or the power button takes it back). Left plays first. With two controllers these are the devices, with one the other is the keyboard.
Data version 3.


## D23 - Widescreen (asked for by the user, 2026-12-30/31)

A picture of 400x224 (about 16:9), off by default: 4:3 stays as the original. The width is a setting of the world
(`World::view_width`, set with `set_view_width`), like the co-op difficulty: not saved with a game, so the simulation
stays deterministic for a given width and nothing changes at 320. Chosen over showing more without telling the
simulation: enemies are active over the whole wider view (the user's choice), openly unlike the original. Towers get
one block of their own walls at the sides, chosen by eye per level (`side_block` in `render/level_view.cpp`), at full
brightness. What is laid out for 320 is drawn at 320 and centred; the recorded demo also plays at 320, as its recording
needs.

## D24 - Music and effects apart (approved 2027-01-01)

Four `SoundDriver`s (music, the player, the second player, the level), each with its own pair of chips, mixed with two volumes
(`SoundMix`). On the console there is one pair, and sounds take voices and the sample channel from each other; the user
chose the better sound over that. Who makes a sound is marked where it is raised (`kCueWorld` in `World::cues`), not by
its number: some numbers are used by both. The second player's are in `World::partner_cues`, and for the event bits
in `World::felt`. Which
sequences are music is fixed (`SoundMix::is_music`). The effects take the music's pace every sample, as the one tempo of
the original gives it to them.

## D25 - Helmet help at the pause (asked for by the user, 2027-01-01)

A third line in the pause's box opens one page per helmet put on in this game (`Match::helmets_found`, one list for two
playing together; saved behind a flag of its own). The texts say what the engine does; the helmets' names are common
knowledge of the game, not read from the ROM. The room behind is the options screen's, widened as the ending's; the
words lie on the menu's finer layer and stay within the 320 of the original, so 4:3 and 16:9 read the same. Big arrows
at the top corners of the whole picture show where there is a page further on; the pages do not go round.

**Co-op camera (approved 2027-01-01).** Close together the camera looks half way between the two. Far apart (half the
picture across, 128 px up and down) it goes with the one moving away from the other the faster, in any direction, and
stays with them until the other is clearly faster. The one who drops out of the picture on an axis they do not lead is
taken along in a bubble; there is no other distance limit. One with nothing at all below them does not lead downwards, so
that a fall out of the level does not drag the camera. Rejected: "follow who has their feet on the ground" up and down,
which holds back the player who leads a descent.

**Co-op deaths (approved 2027-01-01, replaces the six lives of D20).** Three lives, shared. One falling while the other
is in play returns in a bubble and costs no life, only the helmet. A life is spent when nobody is in play (a player in a
bubble is not in play); a line of text over the level follows, then the level starts over, or the game over.
