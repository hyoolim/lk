# Build & Test

CMake with Ninja. Presets: `debug` (default), `release` and `asan` (AddressSanitizer, for catching memory errors and leaks).
Output: `build/debug/lk` and `build/release/lk`.

**Configure before navigating code.** clangd (LSP) reads `compile_commands.json` from `build/debug/`. Run `cmake --preset debug` (configure only, no compilation) to generate it. Without it, clangd has no include paths and type resolution will be wrong.

Tests live in `tests/` as `.lk` files, run via ctest with the `debug` and `asan` presets, e.g. `make test PRESET=asan`. CI runs both on Linux and macOS.

A test file has to end with `.finish`, since `tests/lang/run.sh` checks that all of its tests ran.

`tests/model/model.py` writes random programs and compares what they print with a small model of Link in Python. It says what calls, blocks, variables, `return`, `leave`, `rescue`, loops and methods should do without looking at the C code. The tests run 400 programs, and `make model SEED=2 COUNT=5000` runs others. If Link changes on purpose, the model has to change too.

`make fuzz PRESET=asan` calls the methods written in C with odd arguments and parses broken code, to find crashes. CI runs it too. New native types need a line in `RECEIVERS` in `tests/fuzz/fuzz.py`.

`make gc PRESET=asan` runs the language tests while the garbage collector works at bad moments, to find objects that are used after they're gone. CI runs it too. To look into one test, set `LK_GC_FULL=97` (collects everything every 97 instructions) and run it with the `asan` build.

To run a file: `./build/debug/lk -l stdlib <file.lk>` (`-l stdlib` loads the standard library)
