#!/usr/bin/env python3
# Compares the rules of stdlib/css with the standards of CSS, as a second opinion on the ones of MDN.
# Usage: compare_css.py path/to/madi path/to/stdlib [--more] [path/to/css.json]
#
# The W3C collects the rules of all its standards. They have a lot that no browser does yet, so what
# Madi doesn't take is only listed with --more. What Madi takes and the standards don't is most
# likely a mistake of MDN's or ours, and then this fails. If ours is right, add it to KNOWN with the
# reason. It compares the words, functions and types that a value can have, but not their order.
import json
import os
import re
import subprocess
import sys
import urllib.request

SOURCE = 'https://raw.githubusercontent.com/w3c/webref/curated/ed/css.json'

# Differences that are fine, by the text that's printed for them
KNOWN = {
    'mix-blend-mode: plus-darker': 'Only Safari has it',
    'view-transition-name: match-element': 'Browsers have it',
    'text-emphasis-position: auto': 'Only Firefox has it',
    'font: emoji': 'The name of any font is fine, and this is one that browsers may know',
    'font: fangsong': 'Same as emoji',
    'font-family: emoji': 'Same as emoji',
    'font-family: fangsong': 'Same as emoji',
}

# A type that drafts have a lot of new things for
AS_BROWSERS_DO = {
    'paint': 'none | <color> | <url> [ none | <color> ]? | context-fill | context-stroke',
}

# Types that both have, but which are written in different ways
SAME = {'url', 'color'}
OTHER_NAMES = {'grid-name': 'custom-ident', 'x': 'number', 'y': 'number'}
EVERY_PROPERTY = {'inherit', 'initial', 'revert', 'revert-layer', 'unset'}

# Such as <length [0,∞]>, fit-content(, block and ]
PARTS = re.compile(r"<[^<>]*>|[\w-]+\(|[\w-]*[a-z][\w-]*|\{[^}]*\}|\S")


# What a value can have, by following types. What's inside of a function isn't part of it.
def parts_of(rule, properties, types, left_out):
    seen = set()
    found = set()

    def follow(rule):
        # For each open (, if it's the one of a function
        open_functions = []

        for part in PARTS.findall(rule):
            if part.endswith('('):
                if part != '(' and not any(open_functions) and f'<{part})>' not in left_out:
                    found.add(part + ')')

                open_functions.append(part != '(')
            elif part == ')':
                open_functions.pop()
            elif any(open_functions):
                continue
            elif part.startswith('<') and len(part) > 1:
                name = re.sub(r'\s*\[.*\]$', '', part[1:-1])
                name = OTHER_NAMES.get(name, name)

                if name in seen or f'<{name}>' in left_out:
                    continue

                seen.add(name)
                rules = properties if name.startswith("'") else types

                if name in SAME or name.strip("'") not in rules:
                    found.add(f'<{name}>')
                else:
                    follow(rules[name.strip("'")])
            elif re.search('[a-z]', part) and not part.startswith('{'):
                found.add(part)

    follow(rule)
    return found - EVERY_PROPERTY


def read_ours(madi, stdlib):
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'rules_css.madi')
    run = subprocess.run([madi, '-l', stdlib, path], capture_output=True, text=True)

    if run.returncode != 0:
        sys.exit(run.stdout + run.stderr)

    tables = {}

    for line in run.stdout.splitlines():
        if line.startswith('@'):
            table = tables[line[1:]] = {}
        elif ' = ' in line:
            name, rule = line.split(' = ', 1)
            table[name.strip()] = rule
        else:
            table.update(dict.fromkeys(line.split()))

    return tables['properties'], tables['types'], set(tables['left_out'])


def read_standards(data):
    properties = {one['name']: one['syntax'] for one in data['properties'] if 'syntax' in one}
    types = {one['name'].strip('<>'): one['syntax'] for one in data['functions'] + data['types'] if 'syntax' in one}
    return properties, {**types, **AS_BROWSERS_DO}


def main():
    arguments = [one for one in sys.argv[1:] if one != '--more']
    madi, stdlib = arguments[:2]

    if len(arguments) > 2:
        with open(arguments[2], encoding='utf-8') as file:
            data = json.load(file)
    else:
        with urllib.request.urlopen(SOURCE, timeout=60) as reply:
            data = json.load(reply)

    our_properties, our_types, left_out = read_ours(madi, stdlib)
    properties, types = read_standards(data)
    found = []
    more = {}

    for name, rule in our_properties.items():
        if name not in properties:
            found.append(f'{name}: the whole property')
            continue

        ours = parts_of(rule, our_properties, our_types, left_out)
        theirs = parts_of(properties[name], properties, types, set())
        found += [f'{name}: {part}' for part in sorted(ours - theirs)]

        for part in theirs - ours:
            more.setdefault(part, []).append(name)

    new = [line for line in found if line not in KNOWN]
    old = [line for line in KNOWN if line not in found]

    for line in new:
        print(f'Madi takes it and the standards do not: {line}')

    for line in old:
        print(f'No longer different, so it can go from KNOWN: {line}')

    if '--more' in sys.argv:
        for part, names in sorted(more.items()):
            print(f'Only in the standards: {part} in {", ".join(names)}')

    print(
        f'Compared {len(our_properties)} CSS properties: {len(new)} new differences, {len(found) - len(new)} known ones, '
        f'and {len(more)} words that are only in the standards'
    )
    sys.exit(1 if new or old else 0)


main()
