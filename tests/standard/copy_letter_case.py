#!/usr/bin/env python3
"""Makes src/rt/case_tables.h, which says what upper and lower case are for all letters.

Usage: copy_letter_case.py > src/rt/case_tables.h

It has what Python knows from the Unicode Character Database, so a newer Python can have more letters.
"""

import unicodedata

LAST = 0x10FFFF


def ranges(change):
    """Returns the first, the last, the step and the distance for letters that change to one other."""
    found = []

    for c in range(0x80, LAST + 1):
        if 0xD800 <= c <= 0xDFFF or len(to := change(chr(c))) != 1 or ord(to) == c:
            continue

        by = ord(to) - c
        last = found[-1] if found else None

        if last and last[3] == by and c - last[1] in (1, 2) and (last[0] == last[1] or last[2] == c - last[1]):
            last[1], last[2] = c, c - last[1]
        else:
            found.append([c, c, 1, by])

    return found


def longer(change):
    """Returns the letters that become up to three."""
    for c in range(0x80, LAST + 1):
        if not 0xD800 <= c <= 0xDFFF and len(to := change(chr(c))) > 1:
            yield [c] + [ord(one) for one in to] + [0] * (3 - len(to))


def write(name, type, rows):
    print(f"\nstatic const struct {type} {name}[] = {{")

    for row in rows:
        if type == "range":
            print(f"    {{0x{row[0]:x}, 0x{row[1]:x}, {row[2]}, {row[3]}}},")
        else:
            print(f"    {{0x{row[0]:x}, {{{', '.join(f'0x{c:x}' for c in row[1:])}}}}},")

    print("};")


print("// Made by tests/standard/copy_letter_case.py from version", unicodedata.unidata_version, "of Unicode, so don't")
print("// change it by hand")
print("// clang-format off")
print("#include <stdint.h>\n")
print("// Every letter from first to last, or every second one, is this far from its other case")
print("struct range {\n    uint32_t first, last;\n    int32_t step, by;\n};\n")
print("struct longer {\n    uint32_t from, to[3];\n};")
write("to_upper", "range", ranges(str.upper))
write("to_lower", "range", ranges(str.lower))
write("to_longer_upper", "longer", longer(str.upper))
write("to_longer_lower", "longer", longer(str.lower))
