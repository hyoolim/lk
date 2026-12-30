# Madi Programming Language

Madi is a systems language currently in early development. It is dynamically typed and prototype-based today, with class-based OOP and static typing planned. The current implementation is an interpreter written in C11, which walks through the code and turns what runs more than once into compact steps (`src/exec.h`). The file extension is `.madi`, the executable is `madi`, and the C identifier prefix is `madi_`.

Core stdlib is in `stdlib/`, loaded at runtime via `-l stdlib`. `stdlib/init.madi` is the primary stdlib file.

## Instructions

- For writing code: @.ai/code.md
- For building and testing: @.ai/build.md
- For writing programs in Madi: `skills/madi/SKILL.md`. Read it before writing any `.madi` file

**Keep the skill up to date.** It teaches AI models to write Madi, and only has what's on `main`. When you change the language, the library or a command, update `skills/madi/SKILL.md` and `docs/` in the same commit. The skill has to stay short, so put in what most programs need or what models get wrong, and leave the rest to `docs/`, which `madi guide` prints. If a slip from another language gives a confusing error, make the error better too.
