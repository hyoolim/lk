#!/usr/bin/env python3
"""Compares numbers on this machine with those of expected.txt, which are from Linux.

compare.py command...   The command that runs numbers.madi, such as build/debug/madi -l stdlib
compare.py -            Reads what numbers.madi printed somewhere else

Every digit has to be the same, or a recording from another machine replays differently. Lines with ~ are from the C
library, which can differ in the last digit. They only have to be near, and it says how many differ.
"""
import collections
import math
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).parent
FURTHEST = 4  # In steps from one number to the next one that there is


def is_near(line, other):
    a, b = (float(text.split(" = ")[1]) for text in (line, other))
    return abs(a - b) <= FURTHEST * math.ulp(a)


def main():
    if sys.argv[1:] == ["-"]:
        printed = sys.stdin.buffer.read()
    else:
        printed = subprocess.run([*sys.argv[1:], HERE / "numbers.madi"], stdout=subprocess.PIPE, check=True).stdout

    lines, expected = printed.decode().splitlines(), (HERE / "expected.txt").read_text("utf-8").splitlines()
    wrong, last_digit = [], collections.Counter()

    if len(lines) != len(expected):
        sys.exit(f"There are {len(lines)} lines and not {len(expected)}. After changing numbers.madi, write expected.txt again")

    for line, other in zip(lines, expected):
        if line == other:
            continue
        if line.startswith("~") and line.split(" = ")[0] == other.split(" = ")[0] and is_near(line, other):
            last_digit[line.split()[0][1:]] += 1
        else:
            wrong.append(f"Expected {other}\nbut got  {line}")

    print(f"{len(lines) - len(wrong) - last_digit.total()} of {len(lines)} numbers are the same")
    if last_digit:
        print("Another last digit:", ", ".join(f"{name} {n}" for name, n in last_digit.items()))
    if wrong:
        sys.exit("\n".join(wrong[:20]))


main()
