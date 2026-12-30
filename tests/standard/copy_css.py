#!/usr/bin/env python3
# Makes stdlib/css-from-mdn.madi, which has the rules of CSS as MDN wrote them down.
# Usage: copy_css.py path/to/stdlib [version]
#
# Without a version it takes the newest release. Nothing in that file is changed by hand or in here,
# so its diff shows what's new at MDN. What we do differently is in CSS.madi, with the reasons.
import json
import os
import re
import sys
import urllib.request

RELEASES = 'https://registry.npmjs.org/mdn-data/latest'
FILES = 'https://raw.githubusercontent.com/mdn/data/v{}/css/{}.json'
INDENT = ' ' * 4


def download(address):
    with urllib.request.urlopen(address, timeout=60) as reply:
        return json.load(reply)


def references(rule):
    # <'top'> is a property, and <color> and <rgb()> are types
    for quote, name in re.findall(r"<('?)([A-Za-z0-9-]+(?:\(\))?)[^>]*>", rule):
        yield bool(quote), name


def copy(properties, types):
    wanted = {name for name, row in properties.items()
              if row['status'] == 'standard' and name != '--*' and not name.startswith('-')}
    found, found_types, left = set(), set(), [(True, name) for name in wanted]

    while left:
        is_property, name = left.pop()
        seen, source = (found, properties) if is_property else (found_types, types)

        # Some types only have prose, such as length
        if name in seen or name not in source:
            continue

        seen.add(name)
        left += references(source[name]['syntax'])

    return sorted(found), sorted(found_types)


def table(rows):
    lines = [f'{INDENT}{name} = {" ".join(rule.split())}' for name, rule in rows]

    if any('\\' in line for line in lines):
        sys.exit('There is a backslash in the rules now, so this script needs a change')

    return "'\n" + '\n'.join(lines).replace("'", "\\'") + "\n'"


def main():
    stdlib = sys.argv[1]
    version = sys.argv[2] if len(sys.argv) > 2 else download(RELEASES)['version']
    properties, types = (download(FILES.format(version, name)) for name in ('properties', 'syntaxes'))
    names, type_names = copy(properties, types)
    longhands = [(name, ' '.join(properties[name]['computed'])) for name in names
                 if isinstance(properties[name]['computed'], list)]

    text = f'''# Made by tests/standard/copy_css.py, so don't change it by hand. Run
# make copy-css for a newer version, and see CSS.madi for what Madi does
# differently.
#
# It's from version {version} of https://github.com/mdn/data, which is in
# the public domain (CC0). The rules are written like in the standards, see
# https://developer.mozilla.org/docs/Web/CSS/Value_definition_syntax.
version := '{version}'

# What each property can be
properties := {table((name, properties[name]['syntax']) for name in names)}

# What the names between < and > stand for
types := {table((name, types[name]['syntax']) for name in type_names)}

# Properties that also set others
shorthands := {table(longhands)}
'''

    with open(os.path.join(stdlib, 'css-from-mdn.madi'), 'w', encoding='utf-8') as file:
        file.write(text)

    print(f'Copied {len(names)} properties and {len(type_names)} types from version {version}')


main()
