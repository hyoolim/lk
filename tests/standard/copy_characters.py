#!/usr/bin/env python3
"""Writes stdlib/markdown/characters.madi: the names of characters in HTML, and what Unicode counts as punctuation or a symbol.

copy_characters.py path/to/stdlib
"""
import os
import sys
import unicodedata
from html.entities import html5

names = " ".join(f"{name[:-1]}:{'+'.join(f'{ord(c):x}' for c in html5[name])}" for name in sorted(html5) if name.endswith(";"))

# Characters that Unicode doesn't have yet don't end a range
ranges, start, last = [], None, None
for code in range(0x80, 0x110000):
    kind = unicodedata.category(chr(code))
    if kind[0] in "PS":
        start = code if start is None else start
        last = code
    elif kind not in ("Cn", "Co", "Cs") and start is not None:
        ranges.append(f"{start:x}-{last:x}")
        start = None

with open(os.path.join(sys.argv[1], "markdown", "characters.madi"), "w") as f:
    f.write(f"""# Written by tests/standard/copy_characters.py. Never change this by hand

# The names of characters in HTML, with their numbers in Unicode {unicodedata.unidata_version}
character_names := ' {names} '

# What's punctuation or a symbol, after the first 128 characters
symbol_ranges := '{" ".join(ranges)}'
""")
