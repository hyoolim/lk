This is the reference code of [Argon2](https://github.com/P-H-C/phc-winner-argon2), version 20190702, for hashing passwords. It's by Daniel Dinu, Dmitry Khovratovich, Jean-Philippe Aumasson and Samuel Neves, under CC0 or Apache 2.0, see [LICENSE](LICENSE).

`../password.c` includes these files, so no build has to know about them. Only one line is different: `blake2/blake2.h` includes `"../argon2.h"` instead of `<argon2.h>`.
