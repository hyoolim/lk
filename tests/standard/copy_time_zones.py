#!/usr/bin/env python3
"""Makes stdlib/_time_zones.madi from the tz database, which IANA keeps.

Usage: copy_time_zones.py path/to/stdlib [version]

It takes the newest version of the package tzdata from PyPI, or the one that's given, such as 2026.6. That package is
kept by the people of Python and has what `zic` makes of the rules. Nothing in the file is changed by hand, so its diff
shows what's new.
"""

import hashlib
import io
import json
import re
import struct
import sys
import urllib.request
import zipfile

HEAD = """# Made by tests/standard/copy_time_zones.py, so don't change it by hand. Run
# make copy-time-zones for a newer version.
#
# It's version {version} of https://www.iana.org/time-zones, which is in the public
# domain. Each line is a place and has three or four parts:
#
# - its names
# - the seconds that clocks were ahead of UTC, each with its short name
# - when they changed: a letter for which of those, a for the first, and the
#   seconds since the change before
# - the rule after that, if there's summer time: which one is winter and which
#   is summer, and then for the start and the end of summer the month, the
#   week, the day of the week from 0 for Sunday, and the seconds on that day
version := '{version}'
zones := '
"""


def get(address):
    with urllib.request.urlopen(address) as reply:
        return reply.read()


def download(version):
    info = json.loads(get(f"https://pypi.org/pypi/tzdata/{version + '/' if version else ''}json"))
    wheel = next(file for file in info["urls"] if file["filename"].endswith(".whl"))
    data = get(wheel["url"])

    if hashlib.sha256(data).hexdigest() != wheel["digests"]["sha256"]:
        sys.exit("The download isn't what PyPI says it is")

    return zipfile.ZipFile(io.BytesIO(data))


def read_file(data):
    """Returns the kinds of time, the changes and the rule in a file that zic made."""

    def head(at):
        assert data[at : at + 4] == b"TZif"
        return struct.unpack(">6I", data[at + 20 : at + 44])

    # The first half has the same for old computers
    is_ut, is_std, leap, changes, kinds, letters = head(0)
    at = 44 + changes * 5 + kinds * 6 + letters + leap * 8 + is_std + is_ut
    is_ut, is_std, leap, changes, kinds, letters = head(at)
    assert leap == 0
    at += 44
    times = struct.unpack(f">{changes}q", data[at : at + changes * 8])
    at += changes * 8
    which = data[at : at + changes]
    at += changes
    names = data[at + kinds * 6 :][:letters]
    found = []

    for i in range(kinds):
        offset, _, name = struct.unpack(">iBB", data[at + i * 6 : at + i * 6 + 6])
        found.append((offset, names[name:].split(b"\0")[0].decode()))

    return found, list(zip(times, which)), data.rsplit(b"\n", 2)[1].decode()


NAME = r"(?:<([^>]+)>|([A-Za-z]+))"
TIME = r"(-?)(\d+)(?::(\d+))?"
WEEK = r"M(\d+)\.(\d)\.(\d)(?:/" + TIME + ")?"
RULE = re.compile(f"{NAME}([+-]?)(\\d+)(?::(\\d+))?(?:{NAME}(?:([+-]?)(\\d+)(?::(\\d+))?)?,{WEEK},{WEEK})?$")


def seconds(sign, hours, minutes):
    return (-1 if sign == "-" else 1) * (int(hours) * 3600 + int(minutes or 0) * 60)


def read_rule(rule, kinds):
    """Returns the kind that's used after the last change, or both of them and when they start."""
    found = RULE.match(rule)

    if not found:
        sys.exit(f"Cannot read the rule {rule}")

    parts = found.groups()

    def kind(offset, name):
        if (offset, name) not in kinds:
            kinds.append((offset, name))

        return kinds.index((offset, name))

    offset = -seconds(*parts[2:5])
    winter = kind(offset, parts[0] or parts[1])

    if not (parts[5] or parts[6]):
        return [winter]

    summer = kind(-seconds(*parts[7:10]) if parts[8] else offset + 3600, parts[5] or parts[6])
    numbers = [winter, summer]

    for week in parts[10:16], parts[16:22]:
        numbers += [int(week[0]), int(week[1]), int(week[2]), seconds(*week[3:6]) if week[4] else 7200]

    return numbers


def write_zone(names, data):
    kinds, changes, rule = read_file(data)
    numbers = read_rule(rule, kinds)
    assert len(kinds) <= 26
    texts = []
    before = 0

    for time, which in changes:
        texts.append(f"{chr(97 + which)}{time - before}")
        before = time

    # Without changes the first kind has to be the one of the rule
    if len(numbers) == 1:
        assert kinds[changes[-1][1] if changes else 0] == kinds[numbers[0]]
        numbers = []

    parts = [
        f" {' '.join(names)} ",
        " ".join(f"{offset},{name}" for offset, name in kinds),
        " ".join(texts),
        " ".join(map(str, numbers)),
    ]
    return ";".join(parts).rstrip(";")


def main():
    package = download(sys.argv[2] if len(sys.argv) > 2 else None)
    places = {}

    for name in package.read("tzdata/zones").decode().split():
        # It says nothing about a place
        if name != "Factory":
            places.setdefault(package.read(f"tzdata/zoneinfo/{name}"), []).append(name)

    version = package.read("tzdata/zoneinfo/tzdata.zi").decode().split("\n")[0].split()[-1]
    lines = sorted(write_zone(sorted(names), data) for data, names in places.items())

    with open(f"{sys.argv[1]}/_time_zones.madi", "w", encoding="utf-8") as file:
        file.write(HEAD.format(version=version) + "\n".join(lines) + "\n'\n")

    print(f"Wrote {sum(map(len, places.values()))} names of version {version}")


if __name__ == "__main__":
    main()
