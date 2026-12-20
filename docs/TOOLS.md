# Tools, tricks and debug procedures

## Headless run + state hash (no display needed)
```
$env:SDL_VIDEODRIVER='dummy'
build\local-win\wildside.exe --replay --frames 600 --dump out.ppm
```
Prints `frames=N world_hash=...`. The hash must equal the one printed by `ws_tests` for the same frame count.
`--replay` feeds the built-in procedural input; without it live keyboard/gamepad is used.

## Looking at a frame (PPM → PNG, 3× upscaled)
The Read tool shows PNG, not PPM. Convert with a stdlib-only Python script (no Pillow on this machine):
the one used in Milestone 0 lives in the session scratchpad; re-create it if needed (zlib + struct,
write IHDR/IDAT/IEND, replicate pixels ×3). Consider promoting it to `tools/ppm2png.py` when needed again.

## Guard against ROM leakage
`python tools/check_no_rom.py` — fails on files >256 KiB, ROM-like extensions, or Mega Drive header magic
in tracked files. Run before commits; CI runs it too.

## Regression oracle
Golden hashes in `tests/test_main.cpp` (`kGoldenWorldHash`, `kGoldenFramebufferHash`). On mismatch the test
prints the actual value. Update only for intended behaviour changes.

## Build quirks
- Local Windows paths live in `CMakeUserPresets.json` (git-ignored): `local-win` preset.
- CMake warns `CMAKE_C_COMPILER unused` — harmless (project is CXX only).
- `$<TARGET_RUNTIME_DLLS>` copies `SDL3.dll` next to `wildside.exe` post-build.
- IDE clang diagnostics are unreliable here (no compile_commands.json); trust the CMake build.
