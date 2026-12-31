#!/usr/bin/env python3
"""Compares the HTML that Madi makes from Markdown with the examples of the standard, https://spec.commonmark.org.

compare_markdown.py path/to/madi path/to/stdlib [path/to/spec.txt]
"""
import io
import json
import os
import re
import subprocess
import sys
import tarfile
import tempfile
import urllib.request

VERSION = "0.31.2"
SOURCE = f"https://registry.npmjs.org/commonmark-spec/-/commonmark-spec-{VERSION}.tgz"

# What Madi does differently on purpose
KNOWN = {
    608: "an address without < > is a link too, as on GitHub",
    611: "an address without < > is a link too, as on GitHub",
}


def plain(html):
    # The standard ends some elements as in XML
    return re.sub(r"\s*/>", ">", html)


def main():
    madi, stdlib = map(os.path.abspath, sys.argv[1:3])

    if len(sys.argv) > 3:
        with open(sys.argv[3], encoding="utf-8") as f:
            spec = f.read()
    else:
        with urllib.request.urlopen(SOURCE) as reply:
            with tarfile.open(fileobj=io.BytesIO(reply.read())) as files:
                spec = files.extractfile("package/spec.txt").read().decode()

    spec = spec.replace("→", "\t")
    examples = re.findall(r"^`{32} example\n([\s\S]*?)^\.\n([\s\S]*?)^`{32}$", spec, re.M)

    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "texts.json")
        with open(path, "w") as f:
            json.dump([text for text, _ in examples], f)
        here = os.path.dirname(os.path.abspath(__file__))
        made = subprocess.run([madi, "-l", stdlib, os.path.join(here, "markdown.madi"), path], capture_output=True)

    lines = made.stdout.decode().splitlines()
    if len(lines) != len(examples):
        sys.exit(f"Got {len(lines)} answers for {len(examples)} examples\n{made.stderr.decode()}")

    wrong = 0
    for number, ((text, wanted), line) in enumerate(zip(examples, lines), 1):
        got = json.loads(line)
        if (plain(got) == plain(wanted)) == (number in KNOWN):
            wrong += 1
            print(f"Example {number}: {text!r}\n  wanted {wanted!r}\n  got    {got!r}")

    print(f"Markdown: {len(examples)} examples, {wrong} wrong")
    sys.exit(wrong > 0)


main()
