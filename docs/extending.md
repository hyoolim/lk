# Extending Madi

- [Layout of the repository](#layout-of-the-repository)
- [How a program runs](#how-a-program-runs)
- [Objects in C](#objects-in-c)
- [Writing an extension](#writing-an-extension)
- [Tests](#tests)
- [The website](#the-website)

## Layout of the repository

| Folder | What's in it |
| --- | --- |
| `src/`, `include/` | The interpreter. Each type has a file, such as `list.c` and `list.h` |
| `src/ext/` | Parts that are only loaded when they're used. That's `web.c` and `connection.c`, which use the libcurl of the computer, and `database.c` with SQLite, which is in `src/ext/sqlite/` |
| `src/rt/` | Parts that know nothing about Madi: hash tables, arrays, numbers, character sets and memory |
| `stdlib/` | The part of the library that's written in Madi. `init.madi` is loaded first, and runs `_modules.madi`, which finds libraries and modules |
| `stdlib/check/` | `madi check`, which is a module. `check.madi` says what's in each file |
| `stdlib/replay/`, `past/`, `try/`, `html/`, `css/` | The bigger libraries, which are modules too. The file with the name of the folder says what's in each |
| `stdlib/commands/` | The programs behind `madi check`, `madi record`, `madi test` and the others |
| `playground/` | See [Playground](playground.md) |
| `examples/` | Programs that can be recorded, each with a recording |
| `extra/` | More example programs and an example extension |
| `stdlib/server/` | `madi server`, which tells [editors](editors.md) about a program. It gets that from `stdlib/check/notes.madi` |
| `editors/` | See [Editors](editors.md). The colors and snippets in `madi.tmbundle` are also those of the extension for VS Code. `extra/madi.vim` is for Vim |
| `tests/` | See [Tests](#tests) |
| `website/` | See [The website](#the-website) |
| `logo/` | The [logo](../logo/README.md), and the icons for tabs and phones |

The rules for C code are in [`.ai/code.md`](../.ai/code.md), and `.clang-format` has the formatting.

## How a program runs

1. **`main.c`** makes the interpreter, finds the first library folder with an `init.madi`, runs that, and then your program.
2. **`parser.c`** turns text into a list of instructions, one expression at a time. A program runs while it's being read, so an error in the syntax only shows up when the program gets there. It also rewrites a few forms: `x := 1` becomes a call to `:=` with `'x'` and `1`, and `a ? b ! c` becomes one call to `?` with two blocks.
3. **`vm.c`** runs the instructions. Nearly all of them send a message to an object. It looks for a slot with that name, picks a case for the arguments, and calls it.
4. **`scope.c`** has the scopes. Each call gets one, which holds the arguments and variables and points to the scope around the code, its `parent`.
5. **`func.c`** has functions and how a case is picked. `record.c` has declared types and the checks for them.
6. **`task.c`** decides who goes on when a call that was started with [`~`](language.md#doing-more-than-one-thing-at-once) waits, or when one is done. A C function waits by setting `vm->wait_on`, as `sleep` does.
7. **`gc.c`** frees what nothing refers to anymore. It marks everything that is still in use in one go, and the program waits until it's done.

`watch.c` keeps what each variable was for `madi show`, which `stdlib/what_ran.madi` turns into text. While it's on, `run` in `vm.c` tells it where statements start and scopes end, and the code it looks at gets no compact steps.

`coverage.c` does the same for `MADI_COVERAGE`, and only keeps what ran at all. Each program adds that to a table in the file right away, so it's also there if the program is killed. `stdlib/coverage.madi` compares it with the code. C code that reads a block without running it, as for the fields of a record, calls `madi_coverage_add_fields`.

`stdlib/check/` has `madi check`. It gets what the parser made from `code.c`, collects every name first, and then looks at what uses them. It never runs any of it.

Code that runs more than once is turned into compact steps, which are much faster. `steps.h` makes them and `exec.h` runs them. They only do what's common and simple, and leave everything else to `vm.c`. `if`, `while` and the others are functions in `init.madi`.

## Objects in C

Every object starts with the same header, so a struct for a new type has `struct madi_common o` as its first member. An object has slots, which are its own names and values, and a parent.

A C function that Madi can call gets the object and a scope with the arguments:

```c
static void add_extex(madi_obj_t *self, madi_scope_t *local) {
    ...
    MADI_RETURN(madi_num_new(MADI_VM, sum));
}
```

| Macro or function | What it does |
| --- | --- |
| `MADI_ARG(0)` | The first argument. Its type has been checked already |
| `MADI_RETURN(value)` | Returns a value |
| `MADI_VM`, `MADI_NIL`, `MADI_TRUE`, `MADI_FALSE` | |
| `MADI_STR(object)`, `MADI_LIST(object)` and so on | Says which type an object is, without checking it |
| `MADI_STR_TO_CSTR(value)`, `MADI_NUM_TO_DOUBLE(value)` | Turns a value into one for C |
| `madi_vm_raise_cstr(MADI_VM, "...")` | Raises an error. It doesn't return |
| `madi_obj_alloc_type(parent, size)` | Makes a new type |
| `madi_obj_set_cfunc_madi(type, "name", function, argument types..., NULL)` | Adds a method. Using the same name again adds a case |
| `madi_obj_set_cfunc_result(type, result, "name"..., NULL)` | Says what the methods with these names give, for [`madi check`](check.md). A debug build stops if it isn't true |
| `madi_obj_set_cfield(type, "name", type, offset)` | Shows a member of the struct as a slot |
| `madi_global_set("Name", object)` | Makes a name for everyone |
| `madi_obj_add_ref(self, value)` | Says that `self` now holds `value`, and returns it. Needed when a struct keeps an object that a program gave it. It could be a scope, and those are used again when nothing keeps them |

A type that keeps objects in its struct also needs a mark function, set with `madi_obj_set_mark_func`, so that they aren't freed. `madi_obj_set_alloc_func` sets what happens for a new object, and `madi_obj_set_free_func` cleans up.

## Writing an extension

An extension is a shared library with one function that adds its types. [`extra/ext`](../extra/ext) is a complete one:

```c
void madi_extex_libinit(madi_vm_t *vm) {
    madi_obj_t *extex = madi_obj_alloc_type(vm->t_obj, sizeof(madi_extex_t));
    ...
    madi_global_set("ExtensionExample", extex);
    madi_obj_set_cfunc_madi(extex, "add", add_extex, NULL);
}
```

```sh
cd extra/ext
make
../../build/debug/madi -l ../../stdlib extex.madi    # prints 1 + 2 = 3
```

The Madi side loads it and names the function to call:

```
DynamicLibrary.new(HERE ++ '/+build/libmadi-extex.so', 'madi_extex_libinit')
e := ExtensionExample.new(1, 2)
writeLine(e.add)
```

[`src/ext/web.c`](../src/ext/web.c) is one that keeps memory and connections of its own. CMake builds it next to `madi`, and [`stdlib/web.madi`](../stdlib/web.madi) loads it from there or from a library folder.

`make stdlib` builds a module for MySQL in `extra/my_sql` through `LibraryBuilder`. It isn't part of the library: it's old, needs the MySQL headers, uses linker flags for macOS, and nobody has checked it for long.

## Tests

```sh
make test                                # everything
make coverage                            # how much of the code in Madi that runs
make coverage-c                          # the same for the C code
ctest --preset debug -R lang/list        # one of them
build/debug/madi -l stdlib tests/lang/list.madi
```

| Folder | What it tests |
| --- | --- |
| `tests/lang/` | The language and library, in Madi |
| `tests/unit/` | `src/rt/`, in C |
| `tests/commands/` | `madi check`, `madi record`, `madi test` and the others |
| `tests/steps/` | Random programs that run in both ways that Madi has, which have to do the same. See `make steps` |
| `tests/web/` | Web requests, with a small server on the same computer |
| `tests/api/` | [`madi api`](web-apis.md) with a made-up service, also recorded and replayed |
| `tests/connection/` | Plain and encrypted [connections](library.md#connection), with a server in Python, since Madi can only encrypt the other side of a connection. It hangs up, waits and shows bad certificates |
| `tests/database/` | Random programs that keep the same in a database and in variables, which have to stay the same. See `make database` |
| `tests/pages/` | [Websites](websites.md), with visitors in Python that send what browsers send, and what nobody should |
| `tests/playground/` | The Madi side of the playground |
| `tests/examples/` | The programs in `extra/`, and the recordings in `examples/`. After changing one of those on purpose, [`record.madi`](../tests/examples/record.madi) makes a new recording with the same clicks |

GitHub runs them on Linux and macOS for every push, also with AddressSanitizer.

A language test looks like this. New files in `tests/lang/` are picked up after `cmake --preset debug`:

```
Tester := use('tester').Tester
Tester.new('List').do {
.test('first', [3, 4].first, 3)
.finish
}
```

## The website

[hyoolim.github.io/madi/docs](https://hyoolim.github.io/madi/docs/) has these pages. A program in Madi, `website/`, makes them from the Markdown in `docs/`:

```sh
make docs OUT=path/to/new/folder
```

Open `index.html` in there. `make docs OUT=path/to/new/folder QUICK=1` leaves out running the examples, to look at a change sooner.

- **Every example runs first.** If one gives something else than the page says, nothing is written.
- **A link that leads nowhere is an error,** also one to a heading or to a file in the repository.
- **`docs/README.md` says which pages there are.** Each heading in it is a group in the menu. A page that it doesn't list is an error.
- **Madi makes the pages.** [`Markdown.tree`](library.md#markdown) reads the text, [`HTML`](html.md) and [`CSS`](css.md) check what comes out, and the colors in the code come from how Madi itself reads it.
- **Examples can be run and changed on the page.** `website/browser.js` loads the `madi.js` of the [playground](playground.md) at the first press of Run, so reading doesn't wait for it. An example runs after all earlier ones on its page, with what someone changed in them.
- **A program with `on` gets a timeline** if the command after it is like `printf 'tea\ncoupon\n' | madi run shop.madi`. What each step does is in the page already, so dragging needs no Madi. Changing the code, adding a step or leaving one out plays all of them again. `website/recorded.madi` does that, in the browser and when the page is made.
- **What a browser can't do has no Run button,** such as `Command` and `Database`, and what comes after them under the same heading. `website/pieces.madi` decides that.

To try the buttons, build the playground into a folder first, with the pages in `docs/` in there, and serve it. `node website/check.cjs path/to/folder` runs all examples in the Madi for browsers, and GitHub does that too. `node website/test.cjs path/to/folder` presses the buttons, and needs Playwright.

GitHub makes the site after every push to `main`, next to the [playground](playground.md).
