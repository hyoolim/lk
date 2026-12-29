# Build & Test

CMake with Ninja. Presets: `debug` (default), `release` and `asan` (AddressSanitizer, for catching memory errors and leaks).
Output: `build/debug/lk` and `build/release/lk`.

**Configure before navigating code.** clangd (LSP) reads `compile_commands.json` from `build/debug/`. Run `cmake --preset debug` (configure only, no compilation) to generate it. Without it, clangd has no include paths and type resolution will be wrong.

Tests live in `tests/` as `.lk` files, run via ctest with the `debug` and `asan` presets, e.g. `make test PRESET=asan`. CI runs both on Linux and macOS.

`make fuzz PRESET=asan` calls the methods written in C with odd arguments and parses broken code, to find crashes. CI runs it too. New native types need a line in `RECEIVERS` in `tests/fuzz/fuzz.py`.

`make gc PRESET=asan` runs the language tests while the garbage collector works at bad moments, to find objects that are used after they're gone. CI runs it too. To look into one test, set `LK_GC_STEP=3` (marks 3 objects before every instruction) or `LK_GC_FULL=997` (collects everything every 997 instructions) and run it with the `asan` build.

To run a file: `./build/debug/lk -l stdlib <file.lk>` (`-l stdlib` loads the standard library)
