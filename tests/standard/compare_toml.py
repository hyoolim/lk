#!/usr/bin/env python3
"""Compares what Madi reads as TOML with the tests of the standard, https://github.com/toml-lang/toml-test.

compare_toml.py path/to/madi path/to/stdlib [path/to/toml-test]
"""
import datetime
import glob
import io
import json
import os
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

VERSION = "v2.2.0"
SOURCE = f"https://proxy.golang.org/github.com/toml-lang/toml-test/v2/@v/{VERSION}.zip"

# What Madi does differently on purpose
KNOWN = {
    "valid/float/inf-and-nan.toml": "Madi has no nan",
    "valid/comment/after-literal-no-ws.toml": "Madi has no nan",
    "valid/spec-1.1.0/common-25.toml": "Madi has no nan",
}


def is_same(value, wanted):
    if isinstance(wanted, list):
        return isinstance(value, list) and len(value) == len(wanted) and all(map(is_same, value, wanted))

    if not isinstance(wanted.get("type"), str):
        return isinstance(value, dict) and value.keys() == wanted.keys() and all(is_same(value[k], wanted[k]) for k in wanted)

    kind, text = wanted["type"], wanted["value"]
    made, got = value["type"], value["value"]

    if kind == "float":
        return made == "Float" and float(got) == float(text)

    if kind == "datetime":
        read = lambda s: datetime.datetime.fromisoformat(s.replace("Z", "+00:00"))
        return made == "Time" and read(got) == read(text) and read(got).utcoffset() == read(text).utcoffset()

    if kind in ("datetime-local", "time-local"):
        read = (datetime.datetime if kind == "datetime-local" else datetime.time).fromisoformat
        return made == "String" and read(got) == read(text)

    names = {"string": "String", "integer": "Integer", "bool": "Boolean", "date-local": "Date"}
    return made == names[kind] and got == text


def main():
    madi, stdlib = map(os.path.abspath, sys.argv[1:3])
    here = os.path.dirname(os.path.abspath(__file__))

    with tempfile.TemporaryDirectory() as folder:
        if len(sys.argv) > 3:
            root = sys.argv[3]
        else:
            with urllib.request.urlopen(SOURCE) as reply:
                zipfile.ZipFile(io.BytesIO(reply.read())).extractall(folder)
            root = glob.glob(f"{folder}/github.com/toml-lang/toml-test/*")[0]

        tests = os.path.join(root, "tests")
        with open(os.path.join(tests, "files-toml-1.1.0")) as f:
            names = [n for n in f.read().split() if n.endswith(".toml")]

        made = subprocess.run([madi, "-l", stdlib, os.path.join(here, "toml.madi"), *[os.path.join(tests, n) for n in names]],
                              capture_output=True)
        lines = made.stdout.decode().splitlines()

        if len(lines) != len(names):
            sys.exit(f"Got {len(lines)} answers for {len(names)} files\n{made.stderr.decode()}")

        wrong = 0
        for name, line in zip(names, lines):
            got, problem = json.loads(line), None

            if name.startswith("invalid/"):
                if not got.get("error", "").startswith("Cannot read TOML at line"):
                    problem = got.get("error", "should be an error")
            elif "error" in got:
                problem = got["error"]
            else:
                with open(os.path.join(tests, name[:-5] + ".json"), encoding="utf-8") as f:
                    if not is_same(got["value"], json.load(f)):
                        problem = f"got {got['value']}"
                    elif not got["same?"]:
                        problem = "reads something else after writing it"

            if (problem is None) == (name in KNOWN):
                wrong += 1
                print(f"{name}: {problem or 'is right now, so take it out of KNOWN'}")

    print(f"TOML: {len(names)} files, {wrong} wrong")
    sys.exit(wrong > 0)


main()
