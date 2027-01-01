#!/usr/bin/env python3
"""Compares the time zones of Madi with what Python says about the same data, for random moments.

Usage: compare_time_zones.py path/to/madi path/to/stdlib [seed] [count for each zone]
"""

import datetime
import hashlib
import io
import json
import random
import re
import struct
import subprocess
import sys
import urllib.request
import zipfile
import zoneinfo
from pathlib import Path

EPOCH = datetime.datetime(1970, 1, 1)


def get(address):
    with urllib.request.urlopen(address) as reply:
        return reply.read()


def download(version):
    """The same package that copy_time_zones.madi takes them from."""
    info = json.loads(get(f"https://pypi.org/pypi/tzdata/{version}/json"))
    wheel = next(file for file in info["urls"] if file["filename"].endswith(".whl"))
    data = get(wheel["url"])

    if hashlib.sha256(data).hexdigest() != wheel["digests"]["sha256"]:
        sys.exit("The download isn't what PyPI says it is")

    return zipfile.ZipFile(io.BytesIO(data))


def read_changes(data):
    """Returns when the clocks changed, from a file that zic made."""

    def head(at):
        return struct.unpack(">6I", data[at + 20 : at + 44])

    # The first half has the same for old computers
    is_ut, is_std, leap, changes, kinds, letters = head(0)
    at = 44 + changes * 5 + kinds * 6 + letters + leap * 8 + is_std + is_ut
    changes = head(at)[3]
    return struct.unpack(f">{changes}q", data[at + 44 : at + 44 + changes * 8])


def python_says(zone, seconds):
    utc = (EPOCH + datetime.timedelta(seconds=seconds)).replace(tzinfo=datetime.timezone.utc)
    there = utc.astimezone(zone)
    local = (EPOCH + datetime.timedelta(seconds=seconds)).replace(tzinfo=zone)
    moment = local.astimezone(datetime.timezone.utc).replace(tzinfo=None) - EPOCH
    offset = there.utcoffset()
    return f"{offset.days * 86400 + offset.seconds} {there.tzname()} {moment.days * 86400 + moment.seconds}"


def main():
    madi, stdlib = sys.argv[1:3]
    chance = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    count = int(sys.argv[4]) if len(sys.argv) > 4 else 40
    text = Path(stdlib, "_time_zones.madi").read_text(encoding="utf-8")
    year, letter = re.search(r"version := '(\d+)(\w)'", text).groups()
    package = download(f"{year}.{ord(letter) - 96}")
    asked = []

    for name in package.read("tzdata/zones").decode().split():
        if name == "Factory":
            continue

        data = package.read(f"tzdata/zoneinfo/{name}")
        zone = zoneinfo.ZoneInfo.from_file(io.BytesIO(data), key=name)
        changes = read_changes(data) or [0]

        for i in range(count):
            # Half of them are close to a change
            if i % 2:
                seconds = chance.choice(changes) + chance.choice([-1, 0, 1, chance.randint(-90000, 90000)])
            else:
                seconds = chance.randint(-3000000000, 5000000000)

            asked.append((name, seconds, python_says(zone, seconds)))

    done = subprocess.run(
        [madi, "-l", stdlib, str(Path(__file__).parent / "compare_time_zones.madi")],
        input="".join(f"{name} {seconds}\n" for name, seconds, _ in asked),
        capture_output=True,
        text=True,
    )
    said = done.stdout.splitlines()

    if len(said) != len(asked):
        sys.exit(f"Madi stopped after {len(said)} of {len(asked)}: {done.stderr}")

    wrong = [(ask, line) for ask, line in zip(asked, said) if ask[2] != line]

    for (name, seconds, right), line in wrong[:20]:
        print(f"{name} at {seconds}: Madi says {line}, and Python {right}")

    print(f"Time zones: {len(asked)} moments, {len(wrong)} different")
    sys.exit(len(wrong) > 0)


if __name__ == "__main__":
    main()
