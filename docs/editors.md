# Editors

- [VS Code](#vs-code)
- [TextMate](#textmate)
- [Snippets](#snippets)
- [Other editors](#other-editors)

VS Code and TextMate share the same colors and snippets, and both use the `madi` that's on your computer for the rest.

## VS Code

Build the extension, which needs Node, and install it:

```sh
make editors
code --install-extension editors/vscode/madi.vsix
```

If `madi` isn't installed, say where it is in the settings:

```json
"madi.path": "/Users/me/madi/build/release/madi",
"madi.library": "/Users/me/madi/stdlib"
```

- **Mistakes** from [`madi check`](check.md) show while you type. `"madi.check": false` turns that off.
- **What could come next** shows after a dot, such as the fields of a record, and while you type a name. Ctrl+Space asks for it, also for the fields that a record still needs.
- **Pointing at a name** shows its type or arguments, with the comment above it or what these pages say about it.
- **F12** goes to where a name is defined, and Shift+F12 lists where it's used, also in other files.
- **F2** renames variables, functions, arguments and types everywhere. It refuses if the new name already means something else there. Fields and methods can't be renamed, since anything can have one with the same name.
- **Ctrl+Shift+O** (⇧⌘O) goes to a name in the file, or to one of its `on` and rules.
- **[Formatting](format.md)** happens when you save. To turn that off, set `editor.formatOnSave` to `false` for `[madi]`.
- **[Values](record-and-replay.md#what-each-variable-was)** from the last recording are behind the lines that ran. They come from running its steps again with the code in the editor, so they change while you type, also before you save. The bottom of the window says which step they're from, and a click on that shows another one. `"madi.values": false` turns them off.
- **Commands** are in the menu next to the play button, and have keys:

| Key | What it does |
| --- | --- |
| Ctrl+Alt+R | Runs the program in the terminal. One with `on` or rules runs with [`madi record`](record-and-replay.md), so you can type clicks |
| Ctrl+Alt+P | Replays the last recording of the program with the code as it is now |
| Ctrl+Alt+B | [Tries to break it](try.md) with random clicks |
| Ctrl+Alt+T | Runs the tests of the project, or only the one that's open |
| Ctrl+Alt+, and Ctrl+Alt+. | Shows the values of the step before, or of the next one |
| Ctrl+Alt+V | Shows or hides the values |

## TextMate

Open `editors/madi.tmbundle`, and TextMate installs it. If `madi` isn't installed, set `TM_MADI` to where it is and `TM_MADI_LIBRARY` to the folder of its library, in the settings under Variables.

It also formats when you save, and marks the lines with mistakes. Click a mark to see what's wrong.

| Key | What it does |
| --- | --- |
| ⌘R | Runs the program. One with `on` or rules opens in Terminal, so you can type clicks |
| ⇧⌘R | Replays its last recording |
| ⌃⌘B | Tries to break it |
| ⌃⌘T | Runs the tests |
| ⇧⌘T | Goes to a function or type in the file, which is TextMate's own |

## Snippets

Type the word and press Tab:

| Word | What it makes |
| --- | --- |
| `fn`, `case` | A function, and another case of one |
| `if`, `ife`, `each`, `rescue` | |
| `type`, `action`, `object`, `where` | An `action` comes with its `on` |
| `on`, `ont`, `every` | `ont` is an `on` that takes text |
| `never`, `always`, `eventually` | [Rules](record-and-replay.md) |
| `use`, `needs` | [Modules](language.md#files-and-libraries) |

## Other editors

`extra/madi.vim` has colors for Vim.

`madi server` is what VS Code gets everything from except for the colors and keys. It speaks the [Language Server Protocol](https://microsoft.github.io/language-server-protocol/) over its standard input and output, so other editors can use it too. For Neovim 0.11 or newer, this goes in `init.lua`:

```lua
vim.filetype.add({ extension = { madi = 'madi' } })
vim.lsp.config('madi', { cmd = { 'madi', 'server' }, filetypes = { 'madi' }, root_markers = { '.git' } })
vim.lsp.enable('madi')
```

An editor without that can use other commands:

```sh
madi format - < shop.madi         # reads code and prints it formatted, without changing a file
madi check --editor shop.madi     # only mistakes in this file
madi show --editor shop.gibo 2 < shop.madi
```

`madi format -` prints nothing if the code can't be read, and ends with exit status 1. `madi check --editor` is for one file at a time. If the file uses names that others in its folder define, it's checked together with those, as a part of the [module or program](language.md#files-and-libraries) that it is.

`madi show --editor` gives JSON with what each variable was in a step of a recording, or in the last step without a number. It reads the code to run from its standard input. `notes` has a list with the line, the column to show it at and the text of each. `steps` has their names, `step` the number of this one, `broken` the rules that broke there, and `problem` what went wrong or `null`.
