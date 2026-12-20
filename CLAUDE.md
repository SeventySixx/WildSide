# CLAUDE.md — permanent project instructions

WildSide: a native, cross-platform 2D platform engine inspired by Sega Mega Drive games, with
Kid Chameleon as historical reference. A **functional reimplementation in C++20**, not static
recompilation and not emulation. Purpose: preservation. The user supplies their own ROM dump;
assets are extracted from it locally.

## Language rules
- Talk to the user in **Italian**.
- Code, code comments, commit messages and all docs are in **English**.
- Git identity for this repo is already set locally (`SeventySixx`). Do not change it.
- Commits end with the attribution line required by the session's system reminder.

## Hard rules
1. **No ROM-derived material in git. Ever.** Not bytes, not tables, not extracted images, not
   disassembly listings. `assets_generated/` is ignored. Run `python tools/check_no_rom.py` before commits.
   The user's ROM lives OUTSIDE the repo: `<PROJECT_ROOT>\resources\`.
   Never copy it into the repo tree.
2. No significant architectural change without discussing it with the user first and getting approval.
3. Never present an unverified hypothesis as fact. Label hardware/game claims in `docs/RESEARCH.md`
   as `VERIFIED (how)` or `UNVERIFIED`.
4. Correctness over premature optimisation. Incremental, individually verifiable steps.
5. Avoid third-party dependencies that are not strictly necessary (currently only SDL3).
6. Simulation stays deterministic: fixed timestep, integer/fixed-point only, no floats, no wall-clock,
   no unordered iteration, no `rand()`.
7. `sim` must never include render/platform/SDL headers. Only `platform` includes SDL.
8. **Stay inside `<PROJECT_ROOT>\`** (repo, `resources\`, `ghidra\` and any new subfolder).
   Do not read, write, create, copy, install or delete anything outside it without asking the user FIRST and
   getting an explicit yes for that specific action (approval does not carry over to other actions). This covers
   temp/scratchpad folders, `<TOOLS_DIR>`, `<TOOLS_DIR>`, `%APPDATA%`, system settings. Put scratch files, scripts and
   tool output in a git-ignored folder inside the project (e.g. `WildSide/scratch/`, never committed).
   If a task needs an outside location (running Ghidra, building against SDL3, installing a tool), ask before
   starting and say exactly what will be touched.
   **Standing authorisations (granted by the user 2026-12-20, scope = ROM study only):** run/read Ghidra
   (`<TOOLS_DIR>\ghidra_12.2_PUBLIC`) and the JDK (`<TOOLS_DIR>\jdk-25`), and let them write their own cache/settings
   in the user profile (`%APPDATA%\ghidra`, Java temp). Anything else outside the project folder (e.g.
   `<TOOLS_DIR>\SDL3` for builds, new downloads) still needs a fresh yes.

## Before you start a session
Read, in this order: `docs/HANDOVER.md`, `docs/PROGRESS.md`, `docs/MISTAKES.md`, `docs/TOOLS.md`.

## Keep alive
- Update `docs/PROGRESS.md` and `docs/HANDOVER.md` at the end of every significant phase.
- Log every mistake you make in `docs/MISTAKES.md` (what, why, how to avoid).
- Log every helper tool/trick/debug procedure in `docs/TOOLS.md`.
- Propose (do not silently install) tools/MCP servers that would help; the user decides.

## Build & test (Windows, this machine)
```
cmake --preset local-win          # uses CMakeUserPresets.json (git-ignored, machine-specific)
cmake --build --preset local-win
ctest --preset local-win
```
Generic presets: `default`, `debug`, `tests-only` (no SDL). See README.md.
