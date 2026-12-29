# Build & Test

CMake with Ninja. Presets: `debug` (default), `release` and `asan` (AddressSanitizer, for catching memory errors and leaks).
Output: `build/debug/lk` and `build/release/lk`.

**Configure before navigating code.** clangd (LSP) reads `compile_commands.json` from `build/debug/`. Run `cmake --preset debug` (configure only, no compilation) to generate it. Without it, clangd has no include paths and type resolution will be wrong.

Tests live in `tests/` as `.lk` files, run via ctest with the `debug` and `asan` presets, e.g. `make test PRESET=asan`. CI runs both on Linux and macOS.

`make fuzz PRESET=asan` calls the methods written in C with odd arguments and parses broken code, to find crashes. CI runs it too. New native types need a line in `RECEIVERS` in `tests/fuzz/fuzz.py`.

To run a file: `./build/debug/lk -l stdlib <file.lk>` (`-l stdlib` loads the standard library)
