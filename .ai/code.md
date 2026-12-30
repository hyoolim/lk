# Code Style

## Standard
C11. Style choices worth noting:
- Variable declarations inline, close to first use (including `for` loop init)
- `noreturn` / `stdnoreturn.h` — not `__attribute__((noreturn))`
- `_Static_assert` to document implicit assumptions (e.g. alignment requirements, struct layout)

## Formatting
`.clang-format` is present — run `clang-format -i <file>` to format.

## Blank line rules
- One blank line between functions
- One blank line before and after all control flow statements (if/for/while/switch), including braceless ones — except no preceding blank line if it's the first thing in a block, and no trailing blank line if it's the last
- One blank line before `else`, regardless of whether braces are involved (`} else {`, `} else`, `else {`, bare `else`)
- One blank line before a comment, except when it's the first thing in a block

## Naming
- Everything in `include/` starts with `madi_` or `MADI_`, so that extensions can use it next to other libraries. Parts of `src/rt/` start with their file instead, such as `vec_` and `text_`. A name that's only used in one file needs no prefix
- After that comes the type, always spelled like its file: `madi_str_new`, `MADI_STR(x)`, `MADI_STR_H`. Known short forms are fine, such as `obj`, `str`, `num`, `func`, `instr` and `msg`
- `_` between all words, in macros and enums too: `madi_obj_get_slot`, `MADI_OBJ_IS_TYPE`
- Say what a function does, not which types it takes: `madi_list_set_range`, not `madi_list_set_num_num_list`. Only name a type when there's one function for each, as in `madi_str_find_char` and `madi_str_find_charset`
- `MADI_STR(x)` and the others like it only say which type an object is. A macro that gets something out of one says what: `MADI_MAP_DATA`, `MADI_NUM_TO_DOUBLE`, `MADI_VM_OF`
- Yes or no starts with `is_`, `has_` or another verb. Types end with `_t`, but not the names of enums and structs
- `size`: size of a C data structure in bytes
- `length`: number of elements in a dynamic array, or number of characters in a string
- `at`: index into a string or list
- `first`: pointer to the start of the active range within a buffer (may not be the buffer's start when sliced)
- `start` / `end`: absolute index bounds for a slicing operation
- `offset` / `limit`: relative slicing — `offset` skips n elements from the front, `limit` caps the length; together equivalent to `start = offset`, `end = offset + limit`

## Comments
- Prefer `//`; use `/* */` only for unusually long multi-line comments
- Only where the logic isn't self-evident
- Capitalize the first word; no trailing period unless separating multiple sentences within the same comment
- Write out full words even when the C identifiers are abbreviated (e.g. "vector" not "vec", "character" not "char")

## Conventions
- All madi object structs begin with `struct madi_common o` as their first member
- Boolean fields use `bool`, not `int` or `uint8_t`
- Use `#pragma region <name>` / `#pragma endregion` for IDE folding section markers (clang silently ignores them)
