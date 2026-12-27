# Architecture

Modules are static libraries; dependencies point downward only.

```
apps/game ─► platform ─► render ─► sim ─► data ─► core
                    ├──────────────► sim
                    └──► audio ─► data, core, ymfm
apps/trace ─► sim          apps/sound ─► audio
tests ─► core, data, sim, render, audio      (never platform/SDL)
tools/ (Python): user ROM ─► converters ─► assets_generated/*.wsl ─► engine
```

| Module | Path | Role | Depends on |
|---|---|---|---|
| core | `src/core` | header-only: `Fixed` (16.16), `Rng` (xorshift32), `Hasher` (FNV-1a) | — |
| data | `src/data` | parsers of the engine's own file formats: levels, sprites, screens, cards, demo (see FORMAT.md); no file or device access | core |
| sim | `src/sim` | deterministic world state, placeholder `world_step`, level play `level_world_step`, replays | core, data |
| render | `src/render` | indexed `Framebuffer`, `Palette`, `render_scene`, `render_level`, the F1 menu, placeholder assets | core, data, sim |
| audio | `src/audio` | the two sound chips (FM through ymfm, square waves and noise our own) and the sound driver; no SDL | core, ymfm |
| platform | `src/platform` | SDL3 window, texture upload, integer scaling, keyboard/gamepad, fixed-timestep loop | all, SDL3 |
| apps/game | `apps/game` | CLI parsing, calls `run_app` | platform |
| apps/trace | `apps/trace` | plays a level from a script and prints the player and the objects, to compare with the original | sim |
| apps/sound | `apps/sound` | writes one sound sequence to a WAV file | audio |

The simulation only reports what happened (`World::events`); `platform/sound.cpp` turns that and the change of screens into
sequences for the driver. Without `sound.wsa` it beeps.

Enemies, items and helmet powers live in `sim`. The flow between screens (title, play, game over) lives in `platform`.
There is no save system and no debug viewer. See ROADMAP.

The engine never reads the original ROM: it only knows its own formats. Everything about the original layout (addresses,
compression) lives in `tools/`.

## Key invariants
- **Determinism:** `world_step(World&, Input)` is a pure function of its arguments. Integer /
  fixed-point only. `world_hash()` fingerprints state; replays + hashes are the regression oracle.
- **Fixed timestep:** 60 Hz simulation, accumulator in `platform` (max 5 catch-up steps/frame).
  Rendering reads the world and never mutates it.
- **Render path:** `render_scene` → `Framebuffer` (1 byte/pixel palette index, 320×224 default,
  resolution is a constructor parameter) → `to_rgba` → SDL streaming texture, nearest filtering,
  `SDL_LOGICAL_PRESENTATION_INTEGER_SCALE` for pixel-perfect integer scaling.
- **Palette model:** 256 entries; the first 64 are 4 lines × 16 (tiles), the rest is for actors; index 0 of each tile pixel is transparent; entry 0 is
  the backdrop. Inspired by the console, not an emulation of the VDP.
- **Tilemap cell:** bits 0–10 tile, bits 13–14 palette line (engine-native format, may change).
- **Parallax:** in a level the background moves a quarter as fast as the camera vertically, and each of its rows sideways at
  its own speed (`BGND` chunk); the level itself follows the camera.

## Testing
`tests/test_main.cpp`: dependency-free runner with invented data. Covers fixed-point maths, RNG, the file formats, level
play, blocks, enemies and sound, replay determinism with a golden world hash and a framebuffer golden hash. The golden
hashes pin the placeholder scene; update them deliberately in the same commit as an intended change.

Fidelity is checked separately, against the user's ROM in the emulator of `tools/emu.py` (see TOOLS.md).
