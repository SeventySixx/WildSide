# Architecture

Modules are static libraries; dependencies point downward only.

```
apps/game ─► platform ─► render ─► sim ─► core
                    └──────────────► sim
tests ─► core, sim, render            (never platform/SDL)
```

| Module | Path | Role | Depends on |
|---|---|---|---|
| core | `src/core` | header-only: `Fixed` (16.16), `Rng` (xorshift32), `Hasher` (FNV-1a) | — |
| sim | `src/sim` | deterministic world state, `world_step`, input bits, replays | core |
| render | `src/render` | indexed `Framebuffer`, `Palette`, tiles/tilemaps, `render_scene`, placeholder assets | core, sim |
| platform | `src/platform` | SDL3 window, texture upload, integer scaling, keyboard/gamepad, fixed-timestep loop | all, SDL3 |
| apps/game | `apps/game` | CLI parsing, calls `run_app` | platform |

Planned (not yet present): `data` (own resource format + loaders), `audio`, `game` (states, save),
`tools/` (extractors, asset packer, debug viewer). See ROADMAP.

## Key invariants
- **Determinism:** `world_step(World&, Input)` is a pure function of its arguments. Integer /
  fixed-point only. `world_hash()` fingerprints state; replays + hashes are the regression oracle.
- **Fixed timestep:** 60 Hz simulation, accumulator in `platform` (max 5 catch-up steps/frame).
  Rendering reads the world and never mutates it.
- **Render path:** `render_scene` → `Framebuffer` (1 byte/pixel palette index, 320×224 default,
  resolution is a constructor parameter) → `to_rgba` → SDL streaming texture, nearest filtering,
  `SDL_LOGICAL_PRESENTATION_INTEGER_SCALE` for pixel-perfect integer scaling.
- **Palette model:** 64 entries = 4 lines × 16; index 0 of each tile pixel is transparent; entry 0 is
  the backdrop. Inspired by the console, not an emulation of the VDP.
- **Tilemap cell:** bits 0–10 tile, bits 13–14 palette line (engine-native format, may change).
- **Parallax:** layer B scrolls at camera/2 and wraps horizontally; layer A at camera, no wrap.

## Testing
`tests/test_main.cpp`: dependency-free runner. Covers fixed-point maths, RNG, physics sanity,
replay determinism with a golden world hash, framebuffer golden hash. Golden hashes pin current
placeholder behaviour; update them deliberately in the same commit as an intended change.
