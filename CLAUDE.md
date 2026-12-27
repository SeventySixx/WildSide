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
   The user's ROM lives OUTSIDE the repo, in `<PROJECT_ROOT>\resources\`.
   Never copy it into the repo tree.
2. No significant architectural change without discussing it with the user first and getting approval.
3. Never present an unverified hypothesis as fact. Label hardware/game claims in `docs/public/RESEARCH.md`
   as `VERIFIED (how)` or `UNVERIFIED`.
4. Correctness over premature optimisation. Incremental, individually verifiable steps.
5. Avoid third-party dependencies that are not strictly necessary (currently only SDL3).
6. Simulation stays deterministic: fixed timestep, integer/fixed-point only, no floats, no wall-clock,
   no unordered iteration, no `rand()`.
7. `sim` must never include render/platform/SDL headers. Only `platform` includes SDL.
8. **Stay inside `<PROJECT_ROOT>`** (repo `WildSide\`, `resources\`, `ghidra\` and any new
   subfolder). Do not read, write, create, copy, install, delete or execute anything located outside it without asking the
   user FIRST. An authorisation is valid ONLY for the specific request it was given for: it never carries over to later
   requests, to other paths or to other operations; ask again every time. Inside the folder the user allows freely
   structuring whatever the work needs (new folders, scripts, local tool copies, scratch data in git-ignored `WildSide/scratch/`).
   If the work needs files that live outside (tools such as Ghidra, the JDK, SDL3, compilers), tell the user which ones and let the
   user decide: grant that one operation, or authorise copying them into the project folder.
   **Standing exception (granted by the user 2026-12-21, permanent):** the Claude Code memory folder of this project
   (`.claude\projects\<this project>\memory\` under the user's profile; its path is shown in the session's memory section)
   may be read and written freely.
   **Toolchain:** the user authorised, for that one operation only, copying Ghidra, the JDK, llvm-mingw, SDL3, CMake and Ninja into
   `<PROJECT_ROOT>\toolchain\`. Use only the copies there (see docs/public/TOOLS.md); never go back to the originals.
9. **Publication hygiene (rule added by the user 2026-12-22).** The repo is on GitHub, private at present; keep it fit to be public.
   - Tracked files never contain personal data or machine-specific details: no user names, e-mail addresses, absolute local
     paths, names of other private projects. Use placeholders: `<PROJECT_ROOT>` = the folder that contains `WildSide\`,
     `resources\`, `ghidra\` and `toolchain\` (the parent of this repo); `<TOOLS_DIR>` = a local folder of installed tools.
   - `docs/public/` holds what is useful to the public (architecture, formats, research, roadmap, decisions, tools).
     `docs/private/` (session handover, progress log, mistakes log) is git-ignored and must never be committed or pushed.
   - If something private or personal ever reaches a commit, fixing the latest tree is not enough: clean the history too
     (rewrite every affected commit, e.g. `git filter-branch`), after taking a backup bundle in `scratch/`, then replace the
     remote with `--force-with-lease`. Tell the user before and after. Check with `git log --all -p -S<text>` that nothing is left.

## Before you start a session
Read, in this order: `docs/private/HANDOVER.md`, `docs/private/PROGRESS.md`, `docs/private/MISTAKES.md`, `docs/public/TOOLS.md`.
If `docs/private/` is missing (fresh clone), recreate it: those files are never in git.

## Keep alive
- Update `docs/private/PROGRESS.md` and `docs/private/HANDOVER.md` at the end of every significant phase.
- Log every mistake you make in `docs/private/MISTAKES.md` (what, why, how to avoid).
- Log every helper tool/trick/debug procedure in `docs/public/TOOLS.md`.
- Propose (do not silently install) tools/MCP servers that would help; the user decides.

## Build & test (Windows, this machine)
Always first: `. tools\toolchain.ps1` (PowerShell) - puts ONLY the copies in `..\toolchain\` on PATH and redirects temp/AppData/user.home into `scratch\`.
```
cmake --preset local-win          # uses CMakeUserPresets.json (git-ignored, machine-specific)
cmake --build --preset local-win
ctest --preset local-win
```
Generic presets: `default`, `debug`, `tests-only` (no SDL). See README.md.
