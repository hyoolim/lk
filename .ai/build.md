# Build & Test

CMake with Ninja. Presets: `debug` (default), `release` and `asan` (AddressSanitizer and UndefinedBehaviorSanitizer, for catching memory errors, leaks and what C doesn't define, such as a number that gets too big).
Output: `build/debug/madi` and `build/release/madi`.

**Configure before navigating code.** clangd (LSP) reads `compile_commands.json` from `build/debug/`. Run `cmake --preset debug` (configure only, no compilation) to generate it. Without it, clangd has no include paths and type resolution will be wrong.

Tests live in `tests/` as `.madi` files, run via ctest with the `debug` and `asan` presets, e.g. `make test PRESET=asan`. CI runs both on Linux and macOS.

A test file has to end with `.finish`, since `tests/lang/run.sh` checks that all of its tests ran.

`tests/unit/` has tests for parts of the C code. The ones for `src/rt` also make random changes and compare the result with something that's too simple to be wrong.

`tests/shell.madi` has what test scripts in Madi share, such as running commands. The big checks stay in Python, so that a mistake in Madi can't hide itself.

`tests/model/model.py` writes random programs and compares what they print with a small model of Madi in Python. It says what calls, blocks, variables, `return`, `continue`, `catch`, `finally`, loops and methods should do without looking at the C code. The tests run 400 programs, and `make model SEED=2 COUNT=5000` runs others. If Madi changes on purpose, the model has to change too.

`tests/replay/replay.py` does the same for [record and replay](../docs/record-and-replay.md). It makes random sessions, works out from the start what should happen, and compares that with recording, replaying, and changed pasts of them (`at`, `with`, `without`, `add`, `formerly` and so on). `make replay SEED=2 COUNT=2000` runs others, and `SEED=2000016 COUNT=1` only the program with that number. For every tenth program, it also asks what `madi show` does with saved states (`stdlib/past/states.madi`) after every step, which `MADI_STATES=0` is for. That's the shortest time between two in seconds, and setting it also prints why one couldn't be saved. After a change to `stdlib/replay/`, `stdlib/past/` or `code_change.madi`, run a few thousand with `PRESET=release`.

`make tries` runs `madi try` on the same kind of random programs, and checks that every recording it saves replays the same and breaks what it says. After a change to `stdlib/try/` or `stdlib/replay/`, run it with `PRESET=release` and other seeds.

`make shorten` does the same for `madi shorten`: it shortens random recordings where something goes wrong, and checks that what's left replays the same and goes wrong in the same way. Run it after a change to `stdlib/try/` or `stdlib/replay/` too.

`make fuzz PRESET=asan` calls the methods written in C with odd arguments and parses broken code, to find crashes. CI runs it too. New native types need a line in `RECEIVERS` in `tests/fuzz/fuzz.py`.

`make gc PRESET=asan` runs the language tests while the garbage collector works at bad moments, to find objects that are used after they're gone. CI runs it too. To look into one test, set `MADI_GC_FULL=97` (collects every 97 instructions) and run it with the `asan` build. Most collections leave out the program's own code, see `src/gc.c`. Whatever makes code lead to another object later has to call `MADI_GC_NOTE_CODE`, and the `asan` build stops if something didn't.

Code that runs more than once becomes compact steps, and everything else is done by `run` in `src/vm.c`. `src/steps.h` makes the steps, `src/exec.h` runs them with what's in `src/quick.h` and `src/signs.h`, and `src/leave.h` hands over to `run`. Both ways have to do the same, so a change to one often needs one to the other. `MADI_RUNS` says how often a statement runs before it becomes steps, 2 if it isn't set. The `asan` tests use `MADI_RUNS=0`, so that everything does. To find out which of the two a mistake is in, compare that with `MADI_RUNS=1000000000`.

`tests/machines` compares numbers with those from Linux, digit by digit, so that a recording replays the same on every machine. CI runs it on Linux, on Macs and in the build for browsers. Lines with `~` are from the C library, and can differ in the last digit. After changing `numbers.madi`, write `expected.txt` again.

`tests/steps/steps.py` runs random programs with steps from the start, after two runs, never, and with `src/watch.c` looking at the variables, and all four have to print the same. The programs are mostly loops and conditions that get other kinds of values as they go on. The tests run 300 of them, and `make steps SEED=2 COUNT=3000` runs others. After a change to the interpreter, run a few thousand with `PRESET=release`. When a new kind of code gets steps of its own, add it to the programs.

`make speed` checks that Madi didn't get slower. It counts the instructions that some programs take, with valgrind, so it gives the same numbers every time. CI runs it too, and fails if one takes over 10% more than `tests/speed/expected.txt` says. If that's worth it, or if something got faster, run `make speed UPDATE=1` on Ubuntu and commit the new numbers.

`make coverage` runs the tests and says how much of the code in Madi they ran, with [`madi coverage`](../docs/language.md#how-much-the-tests-run). `MISSING=1` lists what never ran, and `make coverage-report MISSING=1 FILES=stdlib/check` does that for a part of it without running the tests again. `make coverage-c` does the same for the C code with gcc, without what's copied from others. It counts pieces of code such as functions, blocks and both sides of `?`, without knowing what any of them mean. CI runs `make coverage LEAST=94`, which fails below that and is about a point less than it was last time. Raise it when that goes up. For C, the aim is 95% of lines. New code should come with tests that run it. Write them for what could go wrong, and not only to get a piece to run.

Neither has what runs in `make fuzz`, in `make gc`, or in a browser or on a phone. The one for C also misses what a program does between `fork` and starting another one, and anything that's killed with `SIGKILL`.

`make compare` times the same small programs in Madi, Python, Ruby, PHP, Lua, [QuickJS](https://bellard.org/quickjs/) and Node, and leaves out what isn't installed. Python, Ruby, PHP, Lua and QuickJS only interpret, as Madi does, so look at those when working on speed. Madi should be about as fast as Python, and Lua is what to aim for. PHP is the fastest of them in most programs. In `map` that's partly since it turns texts such as `'12'` into numbers when they're keys. Node makes machine code, and is only there to see how far away that is. It isn't one of the tests, since seconds depend on the computer.

`make standard` compares the rules in `html_rules.madi` with the tables of the HTML standard, which it downloads. It isn't one of the tests, since the standard can change on any day. Run it now and then, and after changing the rules. Differences that are fine are in `KNOWN` in `tests/standard/compare.py`, with the reason.

`make standard` also compares the rules of CSS with the standards of the W3C, and `MORE=1` lists what those have and Madi doesn't. Most of that is too new for browsers. It also reads the test files of the TOML project and the examples of CommonMark, see `KNOWN` in `tests/standard/compare_toml.py` and `compare_markdown.py`.

`stdlib/css_from_mdn.madi` has the rules of CSS as MDN writes them. Never change it by hand. `make copy-css` writes it again from the newest version, or from the one in `VERSION`, and `git diff` shows what's new. What Madi leaves out or does differently is at the top of `stdlib/css/tables.madi`, with the reasons. If a new rule makes one of those useless, loading `CSS` raises an error that says which. New properties get a word unless they're in `leave_out`.

`stdlib/_time_zones.madi` has the time zones, and comes from the [tz database](https://www.iana.org/time-zones), which gets a new version a few times a year. Never change it by hand. `make copy-time-zones` writes it again from the newest one, and compares random moments in every zone with what Python says. Tests with a zone only have moments that are over or rules that have been the same for long.

`stdlib/markdown/characters.madi` has the names of characters in HTML, and comes from `tests/standard/copy_characters.madi`. Never change it by hand.

`src/rt/case_tables.h` has upper and lower case, and comes from `tests/standard/copy_letter_case.madi`. Both take their tables from unicode.org, in the newest version or the one that they're given. Never change it by hand either.

`make validators PRESET=release` makes random pages and compares what Madi says about them with [html-validate](https://html-validate.org) and [markuplint](https://markuplint.dev). It needs Node, and isn't one of the tests either. `SEED=2 COUNT=20000` tries others. When they disagree, look it up in the standard. If Madi is right, add it to `tests/standard/validators/known.mjs` with the reason.

The examples in `docs/` and in `skills/madi/SKILL.md` run as tests. `# =>` is what a line gives, and `# Error:` how its error starts. A block with a name, as in ` ```madi shop.madi `, is a whole program, and the commands in a ` ```console ` block after it have to print what's there. Code that can't run by itself goes in a plain block, without `madi`.

`website/` makes the website from `docs/`, see [The website](../docs/extending.md#the-website). `make docs OUT=/tmp/docs PRESET=release` runs all examples and writes it, and CI publishes it with the playground. New pages need a row in `docs/README.md`. After a change to `website/browser.js` or `worker.js`, run `website/test.cjs`, which isn't one of the tests.

`tour/` is what opens in [GitHub Codespaces](../.devcontainer/devcontainer.json). `tests/examples/run.sh` follows it, so the lines that its README says to write have to work.

`tests/server/server.py` talks to `madi server` as an editor does. After a change to what `madi check` knows, or a new kind of code, see that names in it still have the right place.

`tests/database/database.py` runs random programs that keep the same numbers in a database and in variables, with refused steps, errors, timers and changed code, and a rule says that both are always the same. `make database SEED=2 COUNT=200 PRESET=release` runs others. After a change to `stdlib/database/` or `stdlib/replay/`, run a few hundred. With an address as its last argument, such as `postgres://test:test@localhost/test`, `database.py` uses that server, as `tests/services/recordings_test.madi` does. `tests/database/servers.sh` does it with servers that are installed, which is for the Macs of GitHub.

`tests/services/` has tests with real services in Docker, which [`Container`](../docs/library.md#container) starts. `make services PRESET=release` runs them, and `FILES=tests/services/redis_test.madi` only one. They aren't in `make test`, and CI runs them in a job of their own with `ALL=1`, which fails if one is skipped. `make coverage` has them too. New ones are found by their name, `*_test.madi`, and run one after the other, so start containers at once with `Container~start`.

`tests/pack/pack.py` packs random data with `Gzip` and `Zip` and unpacks it with Python, and the other way around, also with mistakes in it. `make pack SEED=2 COUNT=1000` runs others.

`src/argon2` is the official code for hashing passwords. Never change it by hand, see its README. `src/password.c` includes it.

`tests/api/run.sh` has `madi api` write a file for the made-up service in `tea.yaml`, and records, replays and tries a program with it. `tests/lang/open_api_corners.madi` has the odd things that real specs do. After a change to `stdlib/open_api/` or `stdlib/_api.madi`, also write and check files for a few real ones, such as those of GitHub, Stripe and Qdrant from [Web APIs](../docs/web-apis.md).

`tests/pages/pages.py` visits a program with pages as browsers do, and replays what was recorded. It uses the libcurl of the computer, as `web` does.

`src/ext/sqlite` is the official code of SQLite. Never change it by hand. Its README says how to get a newer version.

`make editors` builds the extension for VS Code, and checks that the colors of both editors start and end where Madi itself says that texts, comments and numbers do. The colors and snippets are only in `editors/madi.tmbundle`, and the extension copies them. After a change to the syntax, change the colors there too. CI runs this as well.

`ui/ios/test.sh path/to/new/folder` taps through Meals, the app in `ui/`, on an iPhone simulator, on a Mac with Xcode. `ui/android/test.sh` does the same on an Android phone or emulator that's connected, which CI also does when what the app is made of changes, and `node ui/web/test.js path/to/site path/to/new/folder` in a browser, on what `ui/web/build.sh` made. `ui/mac/test.sh path/to/new/folder` clicks through it in the window that `madi run` opens on a Mac. They aren't in the tests, so run all four after a change to `ui/`, and copy the recordings they make to `tests/ui`, as in `meals-iphone.gibo`. Each of them also opens the recordings from the others. `ui/apple` is for both the iPhone and the Mac. The recipes are made up, by `tests/ui/recipes.madi`, which runs with the Madi from `make build PRESET=release`.

To run a file: `./build/debug/madi -l stdlib <file.madi>` (`-l stdlib` loads the standard library)

`make format` writes all `.madi` files in one style, see [Formatting](../docs/format.md). Run it after changing any. CI runs `make format CHECK=1`, which fails if a file isn't in that style. It leaves out `stdlib/css_from_mdn.madi` and `stdlib/_time_zones.madi`, which are never changed by hand.
