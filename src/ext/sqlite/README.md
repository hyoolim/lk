This is [SQLite](https://sqlite.org) 3.55.0, all of it in one C file, so there's nothing to install and every computer has the same version. It's in the public domain. Never change it by hand.

It's made from the official code on GitHub. For a newer version:

```sh
git clone --depth 1 --branch version-3.55.0 https://github.com/sqlite/sqlite
cd sqlite && ./configure && make sqlite3.c
cp sqlite3.c sqlite3.h path/to/madi/src/ext/sqlite/
```

`CMakeLists.txt` says which parts it has.
