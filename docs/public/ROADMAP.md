# Roadmap

Goal: all the content and features of the original, checked against it running in an emulator.

## Phases

| Phase | Goal | Status (2026-12-27) |
|---|---|---|
| 0 | Foundations: repo, CMake, tests, docs, SDL3 window, integer scaling | **Done** |
| 1 | Deterministic core: input recording to file, replay runner CLI, state hashing | Partly: deterministic core and state hash; no recording of input to a file |
| 2 | Tile rendering: sprites, priorities, scrolling, palette effects, animation | Done as far as the game needs; see DIFFERENCES.md |
| 3 | Simulation: entities, tilemap collisions, moving platforms, hazards | Done; fidelity work goes on |
| 4 | Data pipeline: documented formats, loader, data-driven levels and entities | **Done** (FORMAT.md) |
| 5 | ROM study: Ghidra loader, memory map, findings in RESEARCH.md | Done for what was ported |
| 6 | Extractors: user ROM to engine formats in `assets_generated/` | **Done**: levels, sprites, items, screens, sound |
| 7 | Character and transformations: the nine helmets and their powers | Done; some details unverified |
| 8 | The game playable from start to end | Every screen and level is in; a full play-through by a person is still to do |
| 9 | Audio, polish | Music and sounds play; not compared by ear. No save system |

## Where it stands (measured 2026-12-27)

- All 106 levels load and run without errors (`tools/run_all_levels.py`, 240 frames each).
- Long random games (six per level, up to about 1500 frames): 443 of 630 stay identical to the original all the way
  (`tools/long_play.py`). One pixel or one hit point of difference counts as a failure.

## Next

1. Play through the game by hand and note what looks or sounds wrong.
2. Walkers a frame or two ahead or behind, then the first rush of the chargers.
3. Falls that keep the walking state (level `0B`).
4. Enemies and objects passing through platforms.
5. Sound driver and noise chip against recordings of the original.
6. The slow count at the end of a level.

Each step ends with: tests green, docs updated, commit. Architectural changes require user approval first.
