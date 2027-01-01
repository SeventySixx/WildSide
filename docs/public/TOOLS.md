# Tools, tricks and debug procedures

## Headless run + state hash (no display needed)
```
$env:SDL_VIDEODRIVER='dummy'
build\local-win\wildside.exe --replay --frames 600 --dump out.ppm
build\local-win\wildside.exe --level <file> --play --menu 1 --script "wait 3" --shots <folder>   # <folder>\menu.png: the F1 menu, tab 0..5
```
Prints `frames=N world_hash=...`. The hash must equal the one printed by `ws_tests` for the same frame count.
`--replay` feeds the built-in procedural input; without it live keyboard/gamepad is used.

`--script` with `--shots` also takes `rewind N`, `save 1` and `load 1` (the port's own actions, on the slot set), keeps
its settings and saves in the shots folder (`wildside.cfg` there is read, so filters can be tried), and writes the last
composed picture, filters included, as `screen.png` (or `menu.png` with `--menu`). The filters need a real window: with
`SDL_VIDEODRIVER=dummy` there is no `gpu` renderer.

## Looking at a frame (PPM → PNG, 3× upscaled)
The Read tool shows PNG, not PPM. Convert with a stdlib-only Python script (no Pillow on this machine):
the one used in Milestone 0 lives in the session scratchpad; re-create it if needed (zlib + struct,
write IHDR/IDAT/IEND, replicate pixels ×3). Consider promoting it to `tools/ppm2png.py` when needed again.

## Guard against ROM leakage
`python tools/check_no_rom.py` — fails on files >256 KiB, ROM-like extensions, or Mega Drive header magic
in tracked files. Run before commits; CI runs it too, when started by hand (it is off otherwise).

## Regression oracle
Golden hashes in `tests/test_main.cpp` (`kGoldenWorldHash`, `kGoldenFramebufferHash`). On mismatch the test
prints the actual value. Update only for intended behaviour changes.

## Build quirks
- Local Windows paths live in `CMakeUserPresets.json` (git-ignored): `local-win` preset.
- CMake warns `CMAKE_C_COMPILER unused` — harmless (project is CXX only).
- `$<TARGET_RUNTIME_DLLS>` copies `SDL3.dll` next to `wildside.exe` post-build.
- IDE clang diagnostics are unreliable here (no compile_commands.json); trust the CMake build.

## Ghidra Mega Drive loader (installed 2026-12-20)
- Upstream: `lab313ru/ghidra_sega_ldr` (v2.3, built for Ghidra 11.0.1, **no declared licence** → never copy into this repo).
- Upstream does not load in Ghidra 12.2 as-is (loader API changed: `load(Program, ImporterSettings)`), so it was
  rebuilt locally with `javac` (no Gradle on this machine) after two small patches:
  1. new `load(Program, ImporterSettings)` delegating to the old body;
  2. `SegmentOptions`: skip the "Create Sega 32X / Sega CD segments?" Yes/No dialogs in headless mode (default No).
     **Without this, headless import hangs forever at 0% CPU.**
- Installed in `<TOOLS_DIR>\ghidra_12.2_PUBLIC\Ghidra\Extensions\ghidra_sega_ldr\` (`extension.properties` version=12.2).
- Artifacts/recipe: `<TOOLS_DIR>\_downloads\ghidra_sega_ldr_build\` (README_LOCAL.txt, local_patches.diff), sources in
  `..\ghidra_sega_ldr_src` (pristine) and `..\ghidra_sega_ldr_patched`.
- Rebuild: `javac -d classes -cp <all jars under Ghidra/> $(find src/main/java -name '*.java')`, `jar cf lib/ghidra_sega_ldr.jar -C classes .`,
  copy `Module.manifest` + `extension.properties` + `lib/` into `Ghidra/Extensions/ghidra_sega_ldr/`.

## Headless Ghidra import (works)
```
analyzeHeadless.bat <projdir> <ProjName> -import <rom> -noanalysis
analyzeHeadless.bat <projdir> <ProjName> -process <file> -noanalysis -readOnly -scriptPath <dir> -postScript X.java
```
- **cmd.exe breaks on `)` in paths** (the ROM is named `Kid Chameleon (USA, Europe).md`): use a copy with a simple
  name in a scratch dir, delete it afterwards, and never keep ROM copies/Ghidra projects inside the repo.
- From bash, `.bat` + quoted spaces fails: call it from PowerShell (`Start-Process` with redirected output and a
  `WaitForExit(timeout)` so a hang cannot block the session).
- A Ghidra project made from the ROM is ROM-derived: keep it outside the repo.

## The persistent Ghidra project
Location: `<PROJECT_ROOT>\ghidra\` (outside the repo; ROM-derived, never commit). Created with:
```
analyzeHeadless.bat "<proj dir>" KidChameleon -import "<rom>" -processor 68000:BE:32:default
```
(took < 90 s). Open it in the Ghidra GUI (`ghidraRun.bat`, File > Open Project) or query headless with
`-process "Kid Chameleon USA - Europe.md" -noanalysis -readOnly -postScript X.java`. Use `-readOnly` for
queries so analysis data is not modified; close the GUI before running headless (project lock).

## Reusable Ghidra scripts (tools/ghidra_scripts, tools/ghidra_run.ps1)
`Entry.java` (vectors, header, reset/H-int/V-int code), `Dis.java <hex addr> <n>` (linear disassembly),
`Xref.java <hex addrs...>` (all references), `Words.java <hex addr> <n words>` (big-endian dump),
`Lin.java <from>,<to>[,...]` (linear listing of ranges, also where nothing was analysed; `Dis.java` jumps over such
gaps).
Run: `powershell -File tools/ghidra_run.ps1 -Script Dis.java -ScriptArgs "5aa 120"`. Several scripts in one run:
`-Raw "-postScript Dis.java 5aa 20 -postScript Xref.java fffff80a"`. Output is also saved to `scratch/ghidra_last.txt`
(git-ignored). Work-RAM addresses must be given sign-extended (`fffff80a`, not `ff80a`).
Only ~15–20 s per run. Never paste long disassembly listings into docs (ROM-derived): describe in words + addresses.

## Ghidra traps found while analysing (read before searching)
- **Two RAM blocks:** the loader maps work RAM both at `0x00FF0000-0x00FFFFFF` and at `0xFFFF0000-0xFFFFFFFF`. Short
  absolute accesses (`(0xfffff80a).w`) land in the second; long absolute ones (`0xFF4E58`) in the first. Run `Xref` on
  BOTH forms (`fffff80a` and `00fff80a`), otherwise accesses are missed. (So far no instruction used the long form for
  the variables checked.)
- **cmd.exe special characters in script args:** `|`, `)` and `&` break `ghidra_run.ps1` (the .bat re-parses them).
  Write regexes without them (use `.` for `)` and character classes instead of alternation).
- `Grep.java <regex> [max]` prints instructions whose text matches; instruction text uses Ghidra's format
  (`lea (-0x7a8).w,A4`, `move.w #0x4,(0xfffff820).w`), so write patterns accordingly.
- Indirectly written variables (struct copied through a base register) show only READ xrefs; search for the copy loop instead.
- `Func.java <hex addrs>`: containing function + callers. `Grep.java` found **0** `roxl/roxr/addx` in the code (no bit-stream decompressor).

## ROM asset extractors (tools/)
`python -I tools/extract_sprites.py "<rom>" --out assets_generated/sprites [--sheet N] [--max N] [--scale K]`
Writes grayscale PNGs of the streamed sprite frames (about 300) and optionally `_sheet_widest.png`. Output is ROM-derived:
it goes under `assets_generated/` (git-ignored). Pure standard library (no Pillow). Also `Deref.java <table> <byte index> <n words>`.

`extract_sprites.py` now colours frames with the set palettes: `--pal-mode 2` (default, 15 words) or `1` (12 words), `--gray` for
grayscale. Other Ghidra helpers: `Back.java <addr> <before> <after>` (context around an address).

## Local toolchain (since 2026-12-21; boundary rule 8)
Copied once (user-authorised) into `<PROJECT_ROOT>\toolchain\` (sibling of `WildSide\`, not in git; ~2 GB):
`ghidra` (12.2 with the rebuilt Mega Drive loader inside `Ghidra\Extensions`), `jdk` (25), `llvm-mingw` (clang 23.1.6), `SDL3` (3.4.22),
`cmake` (4.4.4), `ninja`. The one-off copy script is `scratch/copy_toolchain.ps1` (log: `scratch/copy_log.txt`).
- `. tools\toolchain.ps1` sets PATH = toolchain bins + Windows system folders only, `JAVA_HOME`, `GHIDRA_INSTALL_DIR`, and redirects
  `TEMP/TMP`, `USERPROFILE`, `APPDATA`, `LOCALAPPDATA` and Java `user.home` into `WildSide\scratch\` so nothing is written outside.
  VERIFIED: Ghidra's cache landed in `scratch\home\AppData\Local\ghidra`. (I did not inspect the real `%APPDATA%` to prove nothing
  else was written there before the redirect existed.)
- `tools/ghidra_run.ps1` sources it automatically. `CMakeUserPresets.json` uses `${sourceDir}/../toolchain/...` paths.
- Verified after the move: fresh `cmake --preset local-win` + build + `ctest` (1/1) + game replay hash `69dd715514759f22`
  (identical to before the move); `CMakeCache.txt` contains no `<TOOLS_DIR>`, `<TOOLS_DIR>` or WinGet paths.
- The originals (`<TOOLS_DIR>\...`, `<TOOLS_DIR>\...`, WinGet packages) and the earlier download folder `<TOOLS_DIR>\_downloads` are untouched
  and no longer used; deleting them is the user's call (outside the project folder).
- The in-project Ghidra copy is a clone of the user's install: do not update it in place without telling the user.
- cmd.exe also treats `,` and `;` as argument separators: write Ghidra script regexes without commas (use `.`).

`python -I tools/extract_animations.py "<rom>" [--out assets_generated/animations]` -> `animations.json` (ops, loop target, frames used, missing
frames) + `anim_<addr>_<n>f.png` strips + `_all_animations.png`. Stream addresses: `tools/data/anim_stream_addrs.txt` (addresses only; regenerate
with `Callers.java 274 3`, then the harvest logic described in RESEARCH.md). `extract_sprites.py` now exposes `load_streamed_frames(rom)`.
New Ghidra helper: `Callers.java <hex target> [n]` (callers with the n previous instructions on one line).

## Compressed tiles
`python -I -B tools/extract_vram.py "<rom>"` -> `assets_generated/vram/blk_<src>_vram<addr>.png` (grayscale tile sheets, 16 per row).
`python -B tools/test_md_lz.py` tests the decompressor without the ROM.
To find code Ghidra has not disassembled that calls a routine, search the ROM bytes for `4E B9 <abs address>` (`jsr`).

## Levels
`python -I -B tools/extract_levels.py "<rom>" [--level 0x02]` -> `assets_generated/levels/level_XX.png`,
`level_XX_collision.png` (4 px per block; magenta = solid, blue/yellow = slopes) and `levels.json` (headers).

## Enemies
`python -I -B tools/extract_enemies.py "<rom>"` -> `assets_generated/enemies/enemy_NN.png`. `levels.json` from
`extract_levels.py` also lists each level's blocks (`objects_list`) and enemy spawns. Library modules: `md_objects.py`
(packed block lists), `md_entities.py` (blocks, spawns, enemy graphics).

## Playing converted levels
`python -I -B tools/convert_levels.py "<rom>"` then `build\local-win\wildside.exe --level assets_generated\wsl\level_00.wsl`.
Headless: set `SDL_VIDEODRIVER=dummy`, add `--replay --frames N --dump out.ppm`.

`tools/ghidra_scripts/Range.java <from> <to>` disassembles a whole range, forcing code Ghidra's analysis never reached.
Pipe long listings to `scratch/` and read them in pieces.
- `Grep.java` through `ghidra_run.ps1`: a pattern with `[..]` character classes reaches the script mangled
  (`NumberFormatException`, the second argument takes its place). Use `.` instead, or search a saved listing in `scratch/`.

## Dev loop for enemies (added 2026-12-21)
Run from the repo root, after `python -I -B tools/convert_levels.py "<rom>"` and a build.
- `python -I -B tools/find_spawns.py TYPE` : levels that contain enemy type TYPE (level number is hex), with positions.
- `python -I -u -B tools/view_enemy.py 0x06 12 -60 -50 20 80 140` : patches level 0x06's start next to its first type-12 spawn
  (offset dx dy; env `I=n` picks the n-th spawn), renders the listed frame counts headless and writes `scratch/view.png`
  (frames side by side; read it with the Read tool). If the picture does not change between calls the level failed to load:
  run `SDL_VIDEODRIVER=dummy build/local-win/wildside.exe --level scratch/foe/level_06.wsl --frames 20 --dump scratch/foe/v.ppm`
  and read the error ("bad chunk ENMY" = an ENMY entry has the wrong size or an invalid field; entries are 980 bytes).
- `python -I -u -B tools/run_all_levels.py` : all 106 levels, 240 frames each, headless; prints failures. Run it in the
  background (`run_in_background`), it takes several minutes.
- Disassembling: `powershell -NoProfile -File tools\ghidra_run.ps1 -Script Range.java -ScriptArgs "<from> <to>"` (hex, no 0x), pipe to
  `scratch\x.txt`. The enemy type table is at ROM `0x36EC2` (8 bytes per type: palette id, graphics id, long code address); frame
  boxes come from `0x30BF4` (`frame_box()` in convert_levels.py); animation streams are `01 ticks frame16 ...` (`animation()`).
- Python from PowerShell may not exist: use the Bash tool for `python -I -B`. Scratch scripts that patch several source files at
  once were written to `scratch/*.py` (git-ignored); they are throwaways, do not rely on them.


## Helmet powers (added 2026-12-22)
- `wildside --level f.wsl --helmet N [--diamonds N] [--auto-special K]`: wear helmet N from the start (its sprites come from
  `player_N.wss` next to the level); `--auto-special K` presses the special button (C) every K frames (also without `--replay`,
  so a headless run can show a power). Keys: C = special, X = run (A of the original), Z/Space = jump; helmet 4's wave is X held + Start
  and costs two diamonds.
- `python -I -B tools/view_power.py LEVEL HELMET FRAME...` renders those frames side by side to `scratch/view.png` (read it with
  the Read tool). `python -I -B tools/view_wss.py FILE COUNT ACTION...` shows animation first frames of a `.wss` (`scratch/wss.png`).
- In play a helmet comes out of prize boxes; `--helmet` gives one from the start for testing.

## The scenes before the title

`--round N` shows the story and the title as in turn N of the original's attract loop (`tools/compare_intro.py` takes
the same number).

`wildside --level <file> --intro --frames N --dump out.ppm` plays the logo and story headless and writes frame N
(they are about 2500 frames, at 60 a second). With `--frames`, `--intro` ignores keyboard and gamepad: a controller
plugged into the machine otherwise presses buttons in headless runs too.

## Sound

`tools/z80dis.py <rom> fe976 <from> <to>` disassembles the sound program (keep the output in `scratch/`).
`wildside_sound <sound.wsa> <sequence> <seconds> <out.wav>` (built with the project) writes one sequence to a WAV file.

To hear what the game itself plays without a device: `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=disk
SDL_AUDIO_DISK_OUTPUT_FILE=<file>` writes 16-bit stereo at 53267 Hz. Run it from Git Bash with `timeout`; started through
PowerShell's `Start-Process` the dummy window made every loop iteration take about a second.

## Small helpers added 2026-12-24
- `tools/ghidra_scripts/Ranges.java <bytes> <hex> ...`: disassembles the bytes before each address in one Ghidra start
  (for reading what leads to many calls of one routine). Calls themselves are quicker to find by scanning the ROM for
  `4E B9` + the address.
- `wildside --ending` / `--intro` with `--frames N --dump x.ppm` render any moment of those scenes headless.

## Running the original headless (`tools/emu.py`, added 2026-12-24)

A libretro frontend in Python (standard library only) around Genesis Plus GX. The core is **not** in the repository (its
licence is non-commercial): put `genesis_plus_gx_libretro.dll` (64-bit, from the libretro buildbot,
`nightly/windows/x86_64/latest/`) in `<PROJECT_ROOT>/toolchain/gpgx/`. No window, over 2000 frames a second.

```
python -I -B tools/emu.py "<rom>" "boot; warp 0x21; wait 60; right 120; shot scratch/w.ppm; u16 0xfffc40"
python -I -B tools/compare_levels.py "<rom>" 00 21      # original and engine side by side, scratch/compare/
```

As a module it gives the pad, work RAM (read and write), save states, `boot()`, `warp(level)`, `player()` and
`objects(type)`. `warp` needs care: the death that loads the new level goes differently for some pairs, so go through
level `2` and then `0x31` to reach any of the 106. The palette the game is showing is in work RAM (line 1 at `0xFF4E78`).
Useful addresses: player object pointer `0xFFF85E` (+0x1A x, +0x1E y, +0x26 vx, +0x2A vy), level
`0xFFFC44`, helmet `0xFFFC46`, hit points `0xFFFC40`, lives `0xFFFC3E`; enemy objects carry their type at +0x3A.
Put an enemy or the player where a test needs them by writing the position words. Pictures and states come from the ROM:
keep them in `scratch/`.

`ws_trace` scripts accept a part `at X Y` that moves the player there (original coordinates), to compare things far
from the start. A `--frames` run of the game ignores keyboard and controllers, so that a `--dump` picture repeats;
before that (up to 2026-12-24) a connected controller could change the result of `tools/compare_levels.py`.

### Comparing movement

`python -I -B tools/compare_play.py "<rom>" LEVEL "right 60; right+jump 20; wait 40" [--helmet N] [--all]`
plays the same buttons on both and prints position, speed and hit points side by side. It uses `ws_trace`
(`apps/trace`), which can also be run alone; a fifth argument makes it print the enemies too. Console buttons: `b`
jumps, `a` runs, `c` is the helmet's power.

`python -I -B tools/compare_enemies.py "<rom>" [levels]` runs every level on both with the player standing still and
lists, per enemy type, the engine enemies with no original one within 3 px (all 106 levels take about a minute).
Random movement and enemies that depend on the player account for part of what remains.

`python -I -B tools/sweep_play.py "<rom>" [levels]` plays four fixed scripts on every level on both and prints the first
difference of each: the quickest way to find movement rules that are wrong.

`tools/sweep_play.py` lets positions differ by 2 px; set `TOL=0` to see every pixel.

## Playing both and looking: `tools/play.py`
`python -I -B tools/play.py "<rom>" "wait 900; start 5; wait 120" [--port-script S] [--level N] [--every K] [--out DIR]`
runs the buttons on the original (libretro core) and on the whole game (`wildside --script S --shots DIR --every K`,
which plays intro, title, cards and tally as in a window, one step a picture, without sound) and writes sheets with the
original above and the port below, plus the screen the port was on at each step. The two boots differ in length, so the
menus need their own port script. Use it for anything that is *seen*: the position sweeps do not find missing screens,
drawing order or effects, and `--frames` runs skip the title and the cards altogether.

`python -I -B tools/long_play.py "<rom>" [levels] [--frames 1500] [--seeds 3] [--show]` plays longer, seeded random
games (repeatable) on both and prints for each the first difference in position, hit points, helmet, diamonds or score
that lasts 8 frames. All levels take some minutes. Many hit point differences come from enemies with random timing
(archers, chasers): check the objects before changing anything. To see the frames around one, run `compare_play.py`
with `--all` and the script that `long_play.script_of(level, seed, frames)` returns.
`--helmet N` plays with a helmet worn from the start of the level: `emu.warp(level, helmet=N)` writes it while the
level builds its player. Writing the helmet number into a running level does not widen the body, so comparisons made
that way are not valid.

`python -I -B tools/triage.py "<rom>" [levels] [--seeds 6] --out FILE` plays the same games and writes for each how many
frames are identical, the first field that differs and what surrounds the player there; games whose difference the
original itself produces with a scrambled random generator are marked `chance`. `--summary FILE...` adds them up.
"Differs at frame 0" means something happened to the idle player while the level settled, which both sides play through
(on level `3F` it is an archer's random first wait).

With `--level N` both sides start inside the level at the same age. On level 00 the dragon walks into a player who stands
still, so for menus and other flows pick a quiet place (`--level 2`).

## Measuring the original: pictures, sound, RAM (2026-12-25)

- **Waits and fades**: run `emu.Emu` one frame at a time and print each change of the mean brightness of the picture
  (`sum(rgb()[2][::97])`), next to the state word `0xFFFBCA` and `player()`.
- **What is heard**: replace the core's audio callback and take the RMS of 30 frames at a time; a held level music
  shows as silence after the effects:
  `CB = emu.AUDIO_BATCH(lambda data, frames: (buf.append(C.string_at(data, frames * 4)), frames)[1])`,
  `m.core.retro_set_audio_sample_batch(CB)` (keep `CB` referenced).
- **Forcing a death**: word 4 at player object `+0x38` and `0x30` at `+0x3A`; `LIVES` poked to 1 gives the game over.
  The player pointer at `0xFFF85E` is a long: use `m.player()`, not `u16`.
- **Start in the middle of play** opens the pause menu; level `00` is a bad place for flows (the dragon kills a player
  who stands), use `warp(2)`.

## Comparing a screen that needs the player somewhere
For the flag, a death or a game over, add for the time of the test a block in `src/platform/sdl_app.cpp` that reads an
environment variable and, at one step of the script, sets `world.x` / `world.y`; poke the same place into the original
at the same step (`tools/emu.py`, object fields `+0x1A` and `+0x1E`). Remove the block afterwards. Check that converted
pictures are not empty: a sprite placed off the screen converts without any error.

## tools/compare_exits.py: every way out of every level

`python -I -B tools/compare_exits.py <rom> [levels]` puts the player on each exit block and flag on both sides and compares
where he arrives (about 10 minutes for all). Trace script words used: `arrive x y`, `alone` (no enemies, health held).

## tools/compare_boss.py and tools/fight_boss.py

`compare_boss.py <rom> LEVEL X Y` follows a boss with the player standing at X Y; `fight_boss.py <rom> LEVEL [--weak]`
drops the player on it again and again and compares hit points (`--weak`: one blow left). Levels `10`, `1e`, `2a`, `33`.
A blow that kills him or misses is undone (save state) and another head tried; `flag first shown` compares the switch-on.
In the original a bounce still to be taken overrides a move of the player (the tracer's `at` drops it), so the last
boss can take several blows between two moves: compare `+0x3E` of `0xFFFFFB72` before trusting a mismatch there.
`at` keeps the original's timing: from a standing position the fall starts one frame later, as there.
Trace words used: `safe` (health held), `weak` (one hit left).

## tools/compare_ending.py

`compare_ending.py <rom> [--at FRAME ...] [--keep folder]`: plays the original to its ending (last boss, flag, tally),
runs the engine with `--ending`, and for each frame asked for prints the nearest engine picture: differing samples and
offset in frames. The panel's chequer alternates every frame, so compare frames of the same parity.

`python -I -B tools/compare_intro.py <rom> [every]`: logo, story and title against the original, picture by picture,
with the best shift in frames for each sample (needs the built game and converted levels).

With `--script` and `--shots`, `log.txt` has one line per saved frame: step, screen, level, x, y, hit points, vx, vy
(16.16) and the raw 16.16 y; used to follow the demos against the original.

## Which sounds the original asks for (2026-12-27)

The emulator core does not expose the Z80's memory, but a saved state holds it: the 8 KiB start at offset `0x10010`.
The game queues driver commands in the ring at `0x1A40` (64 bytes, write index at `0x36`), as `FF command args...`;
command `0x10 n` starts sequence `n`, `0x12 n` stops it. Reading the ring after every frame gives each sound and its
frame. A scripted run of the game with `--shots` writes the engine's own requests (`events`, `cues`) into `log.txt`.


## Judging a change to the simulation (2026-12-27)

- Run `long_play.py` on every level before and after, six seeds each (`--seeds 6`), and compare game by game, not only
  the totals: keep a change when no game parts earlier without a reason. Eight processes, each with its own part of the
  level list, take a few minutes.
- Gate the commit on the test run (`ctest`, then look at its result) before committing.
- To see why a game parts, read the original's work RAM frame by frame with `Emu.u8/u16/u32`: movement state `0xFA56`,
  lists of crumbling blocks and shards (heads `0xF8C6`, `0xF8CA`, next record at +`0xA`), a walker's rush wait at +`0x42`
  of its object.
- `tools/ghidra_run.ps1 -Script Range.java -ScriptArgs "<from> <to>"`: addresses in hex **without** `0x`.
- `compare_enemies.py` leaves out objects above the top of the map, and `ws_trace` prints an enemy's y one pixel up:
  neither is a difference of the game.

## Shader compiler and filter pictures (2026-12-28)
- DXC (release v1.10.2611 of `microsoft/DirectXShaderCompiler`) is in `<PROJECT_ROOT>/toolchain/dxc`. After changing a
  shader: `python -I -B libs/retrofx/tools/compile_shaders.py ../toolchain/dxc/bin/x64/dxc.exe`.
- A filter is checked without playing by a small program (`scratch/xbr/shot.cpp`): hidden window, `gpu` renderer,
  `Filters::apply` on a frame dumped with `--dump`, `SDL_RenderReadPixels`. It needs `SDL3.dll` on PATH and a real card.
  A missing texture makes SDL's Direct3D 12 code crash: `lldb --batch -o run -o "bt 8" -- ...` shows where.
- While the game is being played its `.exe` cannot be linked over. To test meanwhile, take the link command from
  `ninja -t commands wildside.exe` (last line), change the output name to `wildside_cmp.exe` and run it in the build
  folder; delete the copy afterwards.

## Release and installer
`powershell -ExecutionPolicy Bypass -File tools\make_release.ps1` builds `build\release` (compiler runtime linked in),
runs the tests and writes `dist\WildSide-<version>-win64` and its zip. It needs the embeddable Python of python.org
(3.13, amd64) unpacked in `<PROJECT_ROOT>\toolchain\python-embed`, which also runs the tools of this repo.
`wildside-setup --rom <file> --shot <png> --folder <dir> --python <exe> --converter <py>` installs without a click and
saves a picture of the window at the end (`SDL_VIDEODRIVER=dummy` works, but then every frame takes about a second
when started with `Start-Process`).

## CI (2026-12-30)

`.github/workflows/ci.yml` builds, tests and packages both systems, by hand (Actions page) or on a `v*` tag; the tag
also drafts the release, with `RELEASE_NOTES.md` as its text. Raise `VERSION` in `CMakeLists.txt` and the notes before
tagging. Versions and checksums of what it downloads are in the workflow and in `tools/linux/in_tree.sh`.

## Linux release (2026-12-30)

Built on a Windows machine through WSL (any Debian or Ubuntu system does), inside an Ubuntu 22.04 tree of its own so
that the programs need no newer C library than glibc 2.35. Once, as root: `sh tools/linux/setup_env.sh`. Then, as root
in the repository: `sh tools/linux/build_release.sh`, which leaves the `.tar.gz` and the `.AppImage` in `dist/`.

- Check: install with `wildside-setup --rom <dump> --shot out.png`, then `wildside --level data/level_00.wsl --frames
  300 --dump out.ppm`: the world hash and the picture must equal those of the Windows build.
- Without a display (inside the tree): `SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy SDL_RENDER_DRIVER=software`.
  `/proc` must be mounted, or the programs do not find the SDL beside them.
- Stopping an AppImage run with `APPIMAGE_EXTRACT_AND_RUN` leaves the game running: check with `pgrep wildside`.

## Checking that a change leaves the simulation as it was (2026-12-31)

`tools/sim_hash.cpp` runs the simulation alone, with a fixed script, on every level and with every helmet, and prints a
hash of the states and of their saved bytes (seconds for all). Build it against `libws_sim.a` and `libws_data.a`, run
it on the converted levels before and after, and compare:

```
clang++ -std=c++20 -O2 -Isrc tools/sim_hash.cpp build/local-win/libws_sim.a build/local-win/libws_data.a -static -o scratch/simhash.exe
scratch/simhash.exe <data>/level_*.wsl > scratch/before.txt
```

## Trying co-op and the helmets (2026-12-31)

`wildside --level <data>/level_00.wsl --boxes N` puts helmet N (1..9) in every prize box; `--coop` starts the level given
with two playing together.

## tools/play_original.py: play the original from any level (added 2026-12-31)

`pythonw -I -B tools/play_original.py "<rom>" <level hex>` opens a window on the headless emulator (same core as
`tools/emu.py`, SDL3 from the build folder for window, sound and controller), warped to the level. Arrows, Z/Space jump,
X and C the other two buttons, Enter start; F2 starts the level again, Tab held runs at a quarter of the speed, Esc quits.
For comparing a behaviour by eye with `wildside --level ... --play`.

## Game runs without a window

For automated checks with `--script`/`--shots`, set `SDL_VIDEO_DRIVER=dummy` and `SDL_AUDIODRIVER=dummy`: nothing is shown
or heard and the pictures written are the same. `--widescreen` gives the wide picture whatever the settings say.
To set up a meeting: `--at X Y` starts the player there instead of at the level's start; the script words `drop`
(put the player just above the nearest creature, falling on it) and `safe` (keep at least two hit points). The lines of
`log.txt` end with the camera's position.

- `wildside --strike TYPE --script "wait 40; strike 1; ..."`: each `strike` gives one blow, as if landed on, to the
  nearest creature of that type in play; the frame and its position are printed to stderr. For checking hurt and death.

## Reference saved games (2027-01-01)

`tests/data/saves/*.wssv` were each written by the save code of one version, from invented data; `test_old_saves` loads
them all. Never write an existing file again: a test that fails means the new format breaks players' saves, so put what
is new at the end, behind a flag bit of its own. When the format changes after a release, add one more file: build a
small writer against that version's `src` (`git archive <tag> src libs tests` into `scratch/`, compile `src/sim` and
`src/data` with it) so that the file comes from the code players have.
