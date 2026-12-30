#!/usr/bin/env python3
# Compares the rules in html_rules.madi with the tables at the end of the HTML standard.
# Usage: compare.py path/to/madi path/to/stdlib [path/to/source]
#
# It isn't one of the tests, since the standard can change on any day. It lists what's different and
# fails if there's anything. Most of the time that's a new element or attribute, and then the rules
# need a change. The tables are a summary, where a * says that the real rule is longer. If ours is
# right and the table only leaves something out, add it to KNOWN with the reason.
import html
import os
import re
import subprocess
import sys
import urllib.request

SOURCE = 'https://raw.githubusercontent.com/whatwg/html/main/source'
HERE = os.path.dirname(os.path.abspath(__file__))

# Categories that Madi has a rule for in its table, and the ones it doesn't need there
CATEGORIES = {'flow', 'phrasing', 'metadata', 'heading', 'sectioning'}
OTHER_CATEGORIES = {
    'embedded', 'interactive', 'palpable', 'listed', 'labelable', 'submittable', 'resettable',
    'form-associated', 'script-supporting', 'none',
}

# Ours don't have to be in the standard's tables: names of ours, and attributes from other standards
OUR_CATEGORIES = {'media'}
OTHER_STANDARDS = re.compile(r'aria-|role$')

# Differences that are fine, by the text that's printed for them
KNOWN = {
    'elements: the standard has math, and Madi does not': 'another standard says what is in it',
    'elements: the standard has svg, and Madi does not': 'another standard says what is in it',
    'embed, attributes: the standard has any, and Madi does not': 'finish and find_kind take any',
    'hgroup, categories: Madi has heading, and the standard does not': 'its own section says it is, and this table leaves it out',
    'iframe: Madi says it is not void, and the standard says empty': 'it has an end tag, and takes nothing',
    'map, children: the standard has area, and Madi does not': 'an area is phrasing content',
    'noscript, children: the standard has varies, and Madi does not': 'set_content does that',
    'noscript, children: Madi has transparent, and the standard does not': 'set_content does that',
    'option, children: the standard has text, and Madi does not': 'text is phrasing content',
    'script, children: the standard has script, data, or script documentation, and Madi does not': 'that is text',
    'script, children: Madi has text, and the standard does not': 'that is script, data, or script documentation',
    'selectedcontent: Madi says it is not void, and the standard says empty': 'it has an end tag, and takes nothing',
    'template: Madi says it is not void, and the standard says empty': 'what is in it is not its child',
    'template, children: Madi has any, and the standard does not': 'what is in it is not its child',
}


def text_of(cell):
    return ' '.join(html.unescape(re.sub(r'<!--.*?-->|<[^>]*>', '', cell, flags=re.S)).split())


def items_of(cell):
    return [item.strip() for item in text_of(cell).split(';') if item.strip()]


def table_after(source, heading, columns):
    start = source.find(heading)

    if start < 0:
        sys.exit(f'The standard has no {heading} anymore, so this script needs a change')

    table = source[source.index('<tbody>', start):source.index('</table>', start)]
    rows = [re.split(r'<t[hd]\b[^>]*>', row)[1:] for row in re.split(r'<tr\b[^>]*>', table)[1:]]

    if len(rows) < 20 or any(len(row) != columns for row in rows):
        sys.exit(f'The table after {heading} looks different now, so this script needs a change')

    return rows


def read_standard(source):
    elements = {}

    for name, _, categories, _, children, attributes, _ in table_after(source, '<h3 class="no-num">Elements</h3>', 7):
        # A row can be for many, such as h1 to h6
        tags = re.findall(r'<code[^>]*>([^<]*)</code>', name)

        for tag in tags:
            elements[tag] = {
                'categories': {item.rstrip('*') for item in items_of(categories)},
                'children': items_of(children),
                'attributes': {item.rstrip('*') for item in items_of(attributes)} - {'globals'},
            }

    # The table can leave out attributes that the section of the element has
    for tag, element in elements.items():
        found = re.search(rf'<dfn element><code>{tag}</code></dfn>', source)
        section = source[found.end():source.index('</dl>', found.end())] if found else ''
        listed = re.search(r'>Content attributes</span>:</dt>(.*?)<dt>', section, re.S)

        if listed:
            element['attributes'] |= set(re.findall(r'<dd><code data-x="[^"]*">([^<]*)</code>', listed[1]))

    # Values by element and attribute, where '' is for every element
    values = {}
    rows = table_after(source, '<table id="attributes-1">', 4)
    rows += table_after(source, '<table id="ix-event-handlers">', 4)

    for name, where, _, value in rows:
        for tag in items_of(where):
            tag = '' if tag.startswith('HTML elements') else tag.rstrip('*')
            values[tag, text_of(name)] = text_of(value)

    return elements, values


def read_ours(madi, stdlib):
    done = subprocess.run([madi, '-l', stdlib, os.path.join(HERE, 'rules.madi')], capture_output=True, text=True)

    if done.returncode != 0:
        sys.exit(done.stdout + done.stderr)

    elements, every = {}, {}

    for line in done.stdout.splitlines():
        what, tag, *cells = [cell.strip() for cell in line.split('|')]

        if what == 'element':
            categories, children, is_void = cells
            elements[tag] = {
                'categories': set(categories.split()),
                'children': set(children.split()),
                'is_void': is_void == 'True',
                'attributes': {},
            }
        else:
            attributes = elements[tag]['attributes'] if tag else every
            attributes[cells[0]] = cells[1]

    return elements, every


def compare_sets(where, ours, theirs):
    for name in sorted(theirs - ours):
        yield f'{where}: the standard has {name}, and Madi does not'

    for name in sorted(ours - theirs):
        yield f'{where}: Madi has {name}, and the standard does not'


def compare_kinds(where, kind, value):
    is_flag = value.startswith('Boolean attribute')

    if is_flag != (kind == 'flag'):
        yield f'{where}: Madi says {kind}, and the standard says {value}'
        return

    # Only a plain list of values can be compared, as in "on"; "off"; the empty string
    parts = [part.strip() for part in value.split(';')]

    if all(re.fullmatch(r'"[^"]*"|the empty string', part) for part in parts):
        theirs = {'' if part == 'the empty string' else part.strip('"') for part in parts}

        if set(kind.split(',')) != theirs:
            yield f'{where}: Madi says {kind}, and the standard says {value}'


def compare(ours, standard):
    elements, every = ours
    their_elements, values = standard
    yield from compare_sets('elements', set(elements), set(their_elements))

    for tag in sorted(set(elements) & set(their_elements)):
        our, their = elements[tag], their_elements[tag]
        new = their['categories'] - CATEGORIES - OTHER_CATEGORIES

        for name in sorted(new):
            yield f'{tag}: {name} is a category that this script does not know'

        yield from compare_sets(f'{tag}, categories', our['categories'] - OUR_CATEGORIES, their['categories'] & CATEGORIES)
        children = set()

        for item in their['children']:
            # Such as 'metadata content' and 'one img'
            item = re.sub(r'^one | content$', '', item.rstrip('*'))
            children |= {'script', 'template'} if item == 'script-supporting elements' else {item}

        if (children == {'empty'}) != our['is_void']:
            yield f'{tag}: Madi says it is {"" if our['is_void'] else "not "}void, and the standard says {"; ".join(their["children"])}'

        yield from compare_sets(f'{tag}, children', our['children'], children - {'empty'})

        # The standard has these in two tables, which should be the same.
        # A title means something else on some elements, so it's there again.
        both = their['attributes'] | {name for where, name in values if where == tag}
        yield from compare_sets(f'{tag}, attributes', set(our['attributes']), both - {'title'})

        for name, kind in sorted(our['attributes'].items()):
            if (tag, name) in values:
                yield from compare_kinds(f'{tag}, {name}', kind, values[tag, name])

    theirs = {name for tag, name in values if tag == ''}
    yield from compare_sets('every element', {name for name in every if not OTHER_STANDARDS.match(name)}, theirs)

    for name in sorted(set(every) & theirs):
        yield from compare_kinds(f'every element, {name}', every[name], values['', name])


def main():
    madi, stdlib = sys.argv[1:3]

    if len(sys.argv) > 3:
        with open(sys.argv[3], encoding='utf-8') as file:
            source = file.read()
    else:
        with urllib.request.urlopen(SOURCE, timeout=60) as reply:
            source = reply.read().decode('utf-8')

    standard = read_standard(source)
    found = list(dict.fromkeys(compare(read_ours(madi, stdlib), standard)))
    new = [line for line in found if line not in KNOWN]
    old = [line for line in KNOWN if line not in found]

    for line in new:
        print(line)

    for line in old:
        print(f'No longer different, so it can go from KNOWN: {line}')

    print(f'Compared {len(standard[0])} elements: {len(new)} new differences, {len(found) - len(new)} known ones')
    sys.exit(1 if new or old else 0)


main()
