#!/usr/bin/env python3
"""Runs random programs in four ways, and checks that all of them print the same.

Code that runs more than once becomes compact steps, and everything else is done by run in src/vm.c. MADI_RUNS says how
often a statement runs before it becomes steps, so each program runs with steps from the start, after two runs as
always, and never. The last way is while something keeps what each variable was, see src/watch.c, which must not change
anything either. It stops after some of the program, so it also goes back to steps.

The programs are mostly loops and conditions in small functions, which get other kinds of values as they go on. So what
was simple at first, like the != of a number, needs a call later. tests/model/model.py knows what a program should
print, but it only knows a part of Madi. These programs can use anything, since nothing here has to know what's right.

Usage: steps.py path/to/madi path/to/stdlib [seed] [count]
"""
import concurrent.futures
import os
import random
import subprocess
import sys
import tempfile

WAYS = {'steps from the start': '0', 'steps after two runs': '2', 'no steps': '1000000000', 'someone watching': None}
WATCH = "start_watching := Mirror.of(VirtualMachine).get('watch'); start_watching('{}', {})"
SECONDS = 20

START = """
say := { v | print(v.to_code); v }

# Also where it happened, which recordings have
failed := { e |
    frame := Mirror.of(SCOPE).caller
    lines := []
    while(!frame.nil?) { lines.push!(frame.line); frame = frame.caller }
    say([e.message, lines])
}
O := type { x : Integer; .of := { v | SELF { x = v } } }
P := type(O) { y := 1 }
O.extend {
    get := { | .x + 1 }
    add! := { by | .x += by; SELF }
    big? := { | .x > 4 }
    '+' := { other : Integer | O { x = .x + other } }
    '<' := { other : Integer | .x < other }
    '==' := { other : O | .x == other.x }
    at := { i : Integer | i < 3 ? { .x + i } }
}
a := 1
b := 2
c := 7
d : Integer = 3
text := 'hello'
before := text
letter := 'e'
list := [3, 1, 4]
map := Map.new([[1, 2], ['x', Nil]])
o := O { x = 5 }
keep := { | a }
kept := []
"""

# Everything that a function can get
MIXED = [
    '1', '3', '-2', '0', '2.5', '4611686018427387903', "'x'", "'hello'", "'hello'.at(1)", 'Nil', 'True', 'False', '[1, 2]', '[]', 'o',
    'list', '{ | 2 }', "'l'", "'é'", 'letter', 'text.at(0)',
]

# A text with one letter is kept without an object until something needs one
LETTERS = ['letter', "'h'", "'é'", "'lo'", "''", 'text', 'text.at(-1)', "'a😀'.at(1)", 'String.from_bytes([200])', '(letter ++ \'\')']

# Variables that aren't numbers at first
KINDS = ['text', 'list', 'm']


class Program:
    def __init__(self, seed):
        self.random = random.Random(seed)
        self.loops = self.taken = 0

    def chance(self, part):
        return self.random.random() < part

    def one(self, items):
        return self.random.choice(items)

    def value(self, depth, names):
        k = self.random.random()

        # Mostly numbers, since an error ends the function
        if depth <= 0 or k < .28:
            return self.one(names if k % .1 < .012 else [n for n in names if n not in KINDS])
        if k < .45:
            return str(self.random.randint(-3, 9))
        if k < .47:
            return self.one(MIXED)
        if k < .7:
            # A list times a big number would take all of the memory
            if self.chance(.15):
                return f'({self.value(depth - 1, names)} * {self.random.randint(-2, 9)})'

            return f'({self.value(depth - 1, names)} {self.one(["+", "-", "%", "//", "/"])} {self.value(depth - 1, names)})'
        if k < .8:
            return f'({self.one(["text", "list", "list", "o"])}.at({self.value(depth - 1, names)}) ?? {self.one(names)})'
        if k < .83:
            return self.one([
                f'map.at({self.value(depth - 1, names)}, {self.one(names)})',
                f'(map.at({self.value(depth - 1, names)}) ?? {self.one(names)})',
                f'map.contains?({self.value(depth - 1, names)})',
            ])
        if k < .85:
            return self.one(['list.size', 'text.size', 'o.x', 'o.get', 'list.at(1)', f'{self.one(names)}.to_string', f'{self.one(names)}.size'])
        if k < .95:
            return f'{self.one(["f0", "f1", "f2", "f3"])}({self.value(depth - 1, names)})'
        if k < .97:
            return f'({self.value(depth - 1, names)} ?? {self.value(depth - 1, names)})'

        yes, no = self.value(depth - 1, names), self.value(depth - 1, names)
        return f'({self.test(depth - 1, names)} ? {{ {yes} }} ! {{ {no} }})'

    # What's around && and || matters, so there are many without parentheses
    def test(self, depth, names):
        k = self.random.random()

        if depth > 0 and k < .35:
            return f'{self.test(depth - 1, names)} {self.one(["&&", "&&", "||"])} {self.test(depth - 1, names)}'
        if depth > 0 and k < .4:
            return f'({self.test(depth - 1, names)}).not?'
        if k < .45:
            return self.one(['True', 'False', 'o.big?', f'{self.one(names)}.nil?', f'{self.one(names)} == {self.one(MIXED)}'])
        if k < .49:
            return f'{self.one(LETTERS)} {self.one(["<", ">", "<=", ">=", "==", "!="])} {self.one(LETTERS)}'
        if k < .5:
            return f'[{self.one(LETTERS)}, {self.one(LETTERS)}].sort.contains?({self.one(LETTERS)})'
        if k < .54:
            return f'{self.one(["text", "list"])}.at({self.value(0, names)}) != {self.one(["Nil", *names, *MIXED])}'

        return f'{self.value(depth, names)} {self.one(["<", ">", "<=", ">=", "==", "!=", "!="])} {self.value(depth, names)}'

    def statement(self, depth, names, indent):
        pad, k = '    ' * indent, self.random.random()

        if k < .22:
            changing = [n for n in names if n[0] != 'i' and n not in KINDS]
            return f'{pad}{self.one(changing)} {self.one(["+=", "-=", "=", "="])} {self.value(1, names)}', []
        # Some hide a variable from further out, which the code before it has seen already. In a block only :=* can do that
        if k < .28:
            name = self.one(['a', 'b', 'c', *(f'v{i}' for i in range(5))])
            kind = self.one([':=*', ':=*', ':=*', ':* Integer ='])
            return f'{pad}{name} {kind} {self.value(2, names)}', [name]
        if k < .29:
            self.taken += 1
            one, other = f't{self.taken}', f'u{self.taken}'
            return f'{pad}[{one}, {other} : Integer] := [{self.value(1, names)}, {self.value(1, names)}]', [one, other]
        if k < .33:
            return f'{pad}say({self.value(2, names)})', []
        # A list in itself would never be done printing, so only numbers go into one
        if k < .42:
            return pad + self.one([
                f'o.x += {self.value(1, names)}',
                f'o.add!({self.value(1, names)})',
                f'o = O {{ x = {self.value(1, names)} }}',
                f'o = {self.one(["O", "P"])}.of({self.value(1, names)})',
                f'list(0) = {self.value(1, names)} * 1',
                f'list = {self.one(["[1, 2, 3]", "[Nil, 2.5, 'x', o]"])}',
                f'if(list.size < 9) {{ list.push!({self.value(1, names)} * 1) }}',
                f'map.set!({self.one(names)}, {self.value(1, names)} * 1)',
                'before = text',
                f'letter = text.at({self.value(0, names)}) ?? {self.one(LETTERS)}',
                f'if(text.size < 20) {{ text ++= letter }}',
                f'if(letter.size < 20) {{ letter ++= {self.one(LETTERS)} }}',
                f'map.set!({self.one(LETTERS)}, map.at({self.one(LETTERS)}))',
                f'map = {self.one(["Map.new", "Map.clone", "map.clone", "[5, 6, 7]"])}',
                f"if(text.size < 20) {{ text ++= {self.one(['text', repr('z')])} }}",

                # A function that outlives where it was made
                f'kept.push!({{ | {self.value(1, names)} }})',
            ]), []
        if k < .47:
            return pad + self.one(['return(a)', 'continue', "throw('oops')", 'break', f'return({self.value(1, names)})']), []
        if k < .475:
            return pad + self.change(names), []
        if k < .48:
            return f'{pad}catch {{ e | failed(e); {self.value(1, names)} }}', []
        if k < .49:
            return f'{pad}catch {{ e | failed(e); {self.value(1, names)} }}', []
        if k < .51:
            return f'{pad}finally {{ say({self.value(1, names)}) }}', []
        if k < .52 and depth > 0:
            first, catch, last = (self.block(depth - 1, names, indent) for _ in range(3))
            return f'{pad}try {first} catch {catch}' + (f' finally {last}' if self.chance(.5) else ''), []
        if depth <= 0:
            return pad + self.value(2, names), []
        if k < .67:
            code = f'{pad}if({self.test(2, names)}) {self.block(depth - 1, names, indent)}'

            if self.chance(.3):
                code += f' else if({self.test(1, names)}) {self.block(depth - 1, names, indent)}'
            if self.chance(.5):
                code += f' else {self.block(depth - 1, names, indent)}'
            elif self.loops > 0 and self.chance(.15):
                code = f'{pad}if({self.test(2, names)}) {{ {self.one(["break", "continue"])} }}'

            return code, []
        if k < .9:
            return self.loop(depth, names, indent), []
        if k < .95:
            return f'{pad}{self.through_list(names)}', []

        return f'{pad}{self.random.randint(1, 5)}.times {{ t | {self.statement(0, names + ["t"], 0)[0]} }}', []

    # The loop of each has steps of its own, also inside of map and the others
    def through_list(self, names):
        items = self.one(['list', 'list', 'list', '[1, 2, 3, 4, 5]', "[1, 'x', Nil, 2.5, o]", '[]', 'text', '1.to(4)'])
        how = self.one(['each', 'each', 'map', 'map', 'filter', 'filter', 'count', 'any?', 'find', 'reduce', 'i', 'inside', 'type'])
        inside = names + ['e', 'e']
        code = f'{self.statement(0, inside, 0)[0]}; ' if self.chance(.6) else ''

        if how == 'reduce':
            return f'say({items}.reduce(0) {{ x, e | {code}{self.value(1, inside + ["x"])} }})'
        if how == 'i':
            return f'{items}.each {{ j, e | {code}say({self.value(1, inside + ["j"])}) }}'
        if how == 'inside':
            return f'say({items}.map {{ e | [1, 2, 3].map {{ y | {code}{self.value(1, inside + ["y"])} }} }})'
        if how == 'type':
            return f'say({items}.map {{ e : Integer | {code}{self.value(1, inside)} }})'

        does = self.test(1, inside) if how in ['filter', 'count', 'any?', 'find'] else self.value(2, inside)
        return f'say({items}.{how} {{ e | {code}{does} }})'

    # Something that was found before is different from now on
    def change(self, names):
        return self.one([
            f'{self.one(["f0", "f1", "f2"])} = {{ n | n - {self.one(["n", "a", "b"])} }}',
            f'O.get = {{ | .x + {self.value(0, names)} }}',
            'O.big? = { | .x > 2 }',
            f'd = {{ | {self.value(0, names)} }}',
            'd = { | 5 }',
            'd = 4',
            "O.'==' = { other : O | say('same?'); False }",
            f'O.extra := {self.value(1, names)}',
            f"f{self.random.randint(0, 2)} += {{ n : String | n.size }}",
            'map.at := { key | 5 }',
            'map.contains? := { key -> Boolean | key == 1 }',
            'Map.at += { key : Integer | key + 1 }',
            'map.set! := { key, value | say(key) }',
            'Map.set! += { key : String, value : Integer | say(key) }',
            "Map.contains? += { key : String | key == '1' }",
            "Number.to_string += { | 'number' }",
            "Number.do { .'*' = { other : Number | 5 } }",
            "Number.do { .'%' = { other : Number | SELF > other } }",
            '_on_assign := { name, value | say(name); value }',
            f'say(O {{ x = if(a == {self.value(1, names)}) {{ return(a) }} else {{ {self.value(1, names)} }} }})',
            f'keep = {{ | {self.one(names)} += 1 }}',
            'say(keep())',
            'Sequence.push! = { value | .set!(.size, value); .set!(.size, 0); SELF }',
            "String.'<' = { other : String | say('less?'); True }",
            'String.at = { i : Integer | i < .size ? { \'x\' } }',
            'List.at = { i : Integer | i < .size ? { i * 2 } }',
            'Sequence.each = { block | i := 0; while(i < .size) { block(.at(i)); i += 2 } }',
        ])

    # Goes on for a while at most, whatever the rest of the condition says
    def loop(self, depth, names, indent):
        pad, name = '    ' * indent, f'i{self.loops}'
        self.loops += 1
        names = names + [name]
        tests = [f'{name} < {self.random.randint(1, 9)}']

        if self.chance(.65):
            tests.append(self.one([self.test(1, names), f'text.at({name}) != {self.one(names + MIXED)}', f'list.at({name}) != Nil']))

        if self.chance(.2):
            tests.append(self.test(1, names))

        test = ' && '.join(f'({t})' if '||' in t else t for t in tests)

        # Often nothing but the counting, which is a loop that's done in one go
        lines = [f'{name} += 1'] if self.chance(.3) else None
        body = self.block(depth - 1, names, indent, f'{name} += 1') if lines is None else f'{{ {lines[0]} }}'
        # The same with a break, which has to find its loop from inside of other blocks
        if self.chance(.3):
            body = f'{{\n{pad}    if({test}) {{ {self.value(0, names)} }} else {{ break }}{body[1:]}'
            return f'{pad}{name} := 0\n{pad}loop {body}\n{pad}say({name})'

        return f'{pad}{name} := 0\n{pad}while({test}) {body}\n{pad}say({name})'

    def block(self, depth, names, indent, first=None):
        lines, names = [f'{"    " * (indent + 1)}{first}'] if first else [], list(names)

        for _ in range(self.random.randint(1, 3)):
            code, more = self.statement(depth, names, indent + 1)
            lines.append(code)
            names += more

        return '{\n' + '\n'.join(lines) + '\n' + '    ' * indent + '}'

    def function(self, name, kind, depth, calls):
        names = ['n', 'n', 'm', 'a', 'b', 'c', 'text', 'list']
        lines = []

        for _ in range(self.random.randint(1, 4)):
            code, more = self.statement(depth, names, 1)
            lines.append(code)
            names += more

        result = self.one(['', '', '', '', ' -> Integer', ' -> List?'])
        m = self.one(['m...', 'm...', 'm := [n]', 'm := a', f'd := {self.value(1, ["n", "a", "b"])}, m...'])
        return f'{name} {kind} {{ {self.one(["n", "n", "n : Integer"])}, {m}{result} |\n' + '\n'.join(lines) + '\n}'

    def write(self):
        parts = [START]

        # These call each other, and stop at some point
        parts.append('left := 0')

        for i in range(3):
            parts.append(
                f'f{i} := {{ n | if(left <= 0) {{ return(n) }}; left -= 1; {self.value(2, ["n", "a", "b"])} }}'
            )

        # Mistakes in what these give are found when they're done
        result, value = self.one(['Integer', 'Number', 'String', 'List', 'Integer?']), self.value(2, ['n', 'a', 'b'])
        parts.append(f'f3 := {{ n -> {result} |\n    if(left <= 0) {{ return(n) }}\n    left -= 1\n    {value}\n}}')

        # What a function keeps has to stay as it was, also from inside of a block
        names = ['n', 'x', 'a']
        parts.append(
            f'hold := {{ n |\n    if({self.test(0, ["n", "a"])}) {{\n        x := {self.value(1, ["n", "a"])}\n'
            f'        kept.push!({{ | {self.value(1, names)} }})\n    }}\n    {self.value(1, ["n", "a"])}\n}}'
        )
        parts.append(f'[1, 2, 3, {self.one(MIXED)}, 5].each {{ v |\n    catch {{ e | failed(e) }}\n    left = 9\n    hold(v)\n}}')

        runs = [f'run{i}' for i in range(self.random.randint(1, 3))]

        for name in runs:
            parts.append(self.function(name, ':=', 3, runs))

        # The same functions get more and more kinds of values
        for name in runs:
            first = [self.one(MIXED[:4]) for _ in range(self.random.randint(0, 5))]
            values = first + [self.one(MIXED) for _ in range(self.random.randint(1, 5))]
            parts.append(
                f'[{", ".join(values)}].each {{ v |\n    catch {{ e | failed(e) }}\n    left = 9\n    say({name}(v))\n}}'
            )

            if self.chance(.3):
                parts.append(self.one([self.change(['a', 'b', 'c']), self.change(['a', 'b', 'c']), 'a = 2.5', 'b = Nil']))

        parts.append('say([a, b, c, d, text, before, letter, map.at(letter), list, o.x])')
        parts.append('kept.each { f |\n    catch { e | failed(e) }\n    say(f())\n}')

        # And without a rescue, so that the trace has to be the same too
        parts.append(f'left = 9\nsay({self.one(runs)}({self.one(MIXED)}))')
        return '\n'.join(parts) + '\n'


def run(madi, stdlib, path, runs, seed):
    if runs is None:
        with open(path) as file:
            program = file.read()

        # On its first line, which is empty, so the others keep their numbers
        assert program.startswith('\n')
        path = os.path.join(os.path.dirname(path), 'watched', os.path.basename(path))

        with open(path, 'w') as file:
            file.write(WATCH.format(path, random.Random(seed).choice([50, 1000, 100000])) + program)

    try:
        ran = subprocess.run(
            [madi, '-l', stdlib, path],
            capture_output=True,
            timeout=SECONDS,
            env={**os.environ, 'MADI_RUNS': runs or '2'},
        )
    except subprocess.TimeoutExpired:
        return None

    out, err = (text.decode(errors='replace').replace('/watched/', '/') for text in (ran.stdout, ran.stderr))
    return ran.returncode, out, err


def first_difference(one, other):
    if one is None or other is None:
        return 'one of them took too long'

    for a, b in zip(one, other):
        if a == b:
            continue
        if isinstance(a, int):
            continue

        a, b = a.split('\n') + ['nothing more'], b.split('\n') + ['nothing more']
        at = next(i for i, (x, y) in enumerate(zip(a, b)) if x != y)
        return f'line {at + 1} is\n    {a[at][:200]}\nand not\n    {b[at][:200]}'

    return f'it ended with {one[0]} and not {other[0]}'


def try_program(madi, stdlib, folder, seed):
    path = os.path.join(folder, f'{seed}.madi')

    with open(path, 'w') as file:
        file.write(Program(seed).write())

    results = {way: run(madi, stdlib, path, runs, seed) for way, runs in WAYS.items()}
    expected = results['no steps']
    problems = [
        f'With {way}, {first_difference(result, expected)}' for way, result in results.items() if result != expected
    ]

    # A crash is wrong, even if it's the same every time
    if not problems and expected and (expected[0] < 0 or 'AddressSanitizer' in expected[2]):
        problems = [f'It crashed: {expected[2][-600:]}']

    return seed, path, problems, bool(expected) and expected[0] == 0


def main():
    madi, stdlib = sys.argv[1:3]
    first, count = (int(a) for a in (sys.argv[3:] + ['1', '300'][len(sys.argv) - 3:]))
    failed, done = 0, 0

    with tempfile.TemporaryDirectory() as folder, concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        os.mkdir(os.path.join(folder, 'watched'))

        for seed, path, problems, is_done in pool.map(
            lambda seed: try_program(madi, stdlib, folder, seed), range(first, first + count)
        ):
            done += is_done

            if not problems:
                continue

            failed += 1

            if failed <= 5:
                kept = os.path.join(tempfile.gettempdir(), f'steps-{seed}.madi')
                os.replace(path, kept)
                print(f'FAILED: program {seed}, which is now at {kept}')
                print('\n'.join(problems) + '\n')

    if failed:
        sys.exit(f'{failed} of {count} programs with seed {first} did different things')

    print(f'Steps: {count} programs with seed {first} did the same in {len(WAYS)} ways, and {done} had no error at the end')


if __name__ == '__main__':
    main()
