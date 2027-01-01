#!/usr/bin/env python3
"""Says how many lines of the C code ran in the tests, from what gcc kept while they did. See make coverage-c.

Usage: c.py path/to/build path/to/root [--missing]
"""

import collections
import gzip
import json
import pathlib
import subprocess
import sys
import tempfile

# Copied from others, who test it themselves, and tables without any code
LEFT_OUT = ("src/argon2/", "src/ext/sqlite/", "src/rt/case_tables.h")


def read(build):
    """Gives how often each line of each file ran."""
    files = collections.defaultdict(collections.Counter)
    notes = [str(p) for p in sorted(build.rglob("*.gcno")) if "sqlite" not in str(p)]

    with tempfile.TemporaryDirectory() as folder:
        # Each has its own name in there, also those from folders with the same file
        subprocess.run(["gcov", "--json-format", "--preserve-paths", "--hash-filenames", *notes], cwd=folder, check=True, capture_output=True)

        for path in pathlib.Path(folder).glob("*.gcov.json.gz"):
            with gzip.open(path) as file:
                found = json.load(file)

            for one in found["files"]:
                name = pathlib.Path(found["current_working_directory"], one["file"]).resolve()

                for line in one["lines"]:
                    files[name][line["line_number"]] += line["count"]

    return files


def main():
    build, root = (pathlib.Path(p).resolve() for p in sys.argv[1:3])
    total = collections.Counter()
    rows = []

    for path, lines in read(build).items():
        name = path.relative_to(root).as_posix() if path.is_relative_to(root) else ""

        if not name.startswith("src/") and not name.startswith("include/") or name.startswith(LEFT_OUT):
            continue

        missing = sorted(line for line, count in lines.items() if count == 0)
        rows.append((name, len(lines) - len(missing), len(lines)))
        total["ran"] += len(lines) - len(missing)
        total["all"] += len(lines)

        if "--missing" in sys.argv:
            for line in missing:
                print(f"{name}:{line}: never ran")

    if not rows:
        sys.exit("Nothing ran. Use make coverage-c")

    # Rounded down, so that only all of it is 100
    for name, ran, lines in [*sorted(rows), (f"all {len(rows)} files", total["ran"], total["all"])]:
        print(f"{ran * 1000 // lines / 10:5.1f}%  {name}")


main()
