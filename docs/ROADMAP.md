# Roadmap

| Phase | Goal | Status |
|---|---|---|
| 0 | Foundations: repo, CMake, tests, docs, SDL3 window, integer scaling, placeholder scene | **Done** |
| 1 | Deterministic core: input recording to file, replay runner CLI, state hashing tooling | Next |
| 2 | Tile rendering: sprites, priorities, scroll modes (per-cell/per-line), palette effects, placeholder animation | |
| 3 | Simulation: entities, tilemap collisions, moving platforms, hazards, configurable hitboxes | Started: block and slope collision |
| 4 | Data pipeline: documented resource format, loader, data-driven levels/entities (test data) | Levels done; entities pending |
| 5 | ROM study: Ghidra loader, memory map, formats documented in RESEARCH.md | Graphics and level formats done |
| 6 | Extractors: user ROM → engine format in `assets_generated/` | Levels done; sprites pending |
| 7 | Character & transformations: modular abilities system | |
| 8 | First faithful level playable end-to-end | |
| 9 | Audio, save system, polish; further levels | |

Each phase ends with: tests green, docs updated (PROGRESS, HANDOVER), commit. Architectural changes
inside a phase require user approval first.
