"""Looks for ways to crash Madi, which the other tests don't since they check what works.

    calls: calls the methods written in C with odd arguments
    code:  parses pieces of the tests and the standard library with random changes

An error is fine, but not a crash, a report from the sanitizer or something that never ends.
Usage: fuzz.py path/to/madi path/to/stdlib [seed] [rounds]. The same seed does the same as long as the code is the same.
"""
import glob
import itertools
import os
import random
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

madi, lib = (os.path.abspath(path) for path in sys.argv[1:3])
seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
rounds = int(sys.argv[4]) if len(sys.argv) > 4 else 20
root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
workers = os.cpu_count() or 1

# What to call the methods of each type on, by the name that it has where C registers them
RECEIVERS = {
    "line": ["line", "deaf_line()"],
    "ch": ["0ca", "0c😀"],
    "charset": ["'a-z'.toCharacterSet", "CharacterSet.new"],
    "csv": ["CSV"],
    "toml": ["TOML"],
    "gzip": ["Gzip"],
    "zip": ["Zip"],
    "hash": ["Hash"],
    "hex": ["Hex"],
    "base64": ["Base64"],
    "code": ["Madi._read('{ x | x > 1 }').at(0).at(0)", "Madi.Code"],
    "cptr": ["CPointer.new"],
    "database": ["Database.open_file(':memory:', False)", "Database.open_file(':memory:', True)"],
    "dir": ["Directory.new('/')", "Directory"],
    "env": ["Environment"],
    "f": ["{ x | x }", "[]@at", "Function.new"],
    "file": ["File.new", "File.new('/')", "STDIN"],
    "func": ["{ x | x }", "[~nap(1)]@at"],
    "gfunc": ["({ x | x } + { x, y | y })", "GenericFunction.new"],
    "gl": ["'abc'", "[1, 2]", "Vector.new.insert!(0, 3).insert!(1, -5)"],
    "json": ["JSON"],
    "madi": ["Madi"],
    "list": ["[1, 2, 3]", "[]"],
    "map": ["Map.new", "Map.new([[1, 2]])"],
    "mirror": ["Mirror.of(SCOPE)", "Mirror"],
    "num": ["5", "-1", "0", "2.5", "9223372036854775807"],
    "obj": ["Object._alloc", "[1]", "Object._alloc.do { ._type = Function }", "String"],
    "pipe": ["Pipe.new"],
    "process": ["VirtualMachine._retrieve('start program')(['true'], '', [], 'abc', 1)", "VirtualMachine._retrieve('start program')(['true'], '', [], '', 0)"],
    "record": [
        "{ | type { a : Integer = 1 } }()",
        "{ | T := type { a : Integer = 1 }; T { } }()",
        "{ | T := type { a : Integer = 1 }; type { b : String = ''; formerly('c') { b } } }()",
        "{ | T := type { a : Integer = 1 }; U := type { a : Object, c : List = [] }; T { } .as(U) }()",
        "{ | T := type { a : Integer = 1 }; Map.new.as(T) }()",
        "{ | T := type { a : Integer = 1 }; V := type { a : Integer; b : list_of(String) = [] }; T { } .as(V) }()",
    ],
    "scope": ["SCOPE"],
    "server": ["VirtualMachine._retrieve('new server')(0, False)"],
    "sig": ["Signature.new", "{ x | x }.signature.at(0)"],
    "str": ["'abc'", "''", "'aé마😀'", "String.from_bytes([97, 195, 225, 128])"],
    "task": ["VirtualMachine._retrieve('new later')()"],
    "parcel": ["VirtualMachine._retrieve('parcel')", "VirtualMachine._retrieve('parcel')._write([1, 'a'], [], 'No')"],
    "isolate": ["VirtualMachine.isolate"],
    "vec": ["Vector.new", "Vector.new.insert!(0, 3).insert!(1, -5)"],
}
ARGUMENTS = [
    "-1", "0", "3", "1.5", "99999", "-2147483648", "9223372036854775807", "''", "'abc'", "'aé마😀'", "0ca", "0c마", "[]", "[1, 'a']",
    "Nil", "True", "Map.new", "{ x | x }", "{ 1 }", "Object._alloc", "Object", "File.new('x')", "'a-z'.toCharacterSet",
    "Object._alloc.do { ._type = List }", "Object._alloc.do { ._type = String }", "Object._alloc.do { ._type = Integer }",
    "SCOPE", "String", "Integer", "Error.new", "Vector.new.insert!(0, 99)", "~nap(3)", "~nap('abc')", "[~nap(1)]",
]  # fmt: skip

# These change files, never end, or go somewhere else
SKIPPED = {"delete!", "_delete", "move!", "leave", "redo", "retry", "sleep"}
SKIPPED_WITH = {("server", "wait"), ("database", "open"), ("line", "look_up")}
# Nobody visits, so that waits forever, the next makes files, and the last asks other computers
REGISTRATION = r'madi_obj_set_cfunc_\w+\(\s*(?:vm->t_)?(\w+),\s*"([^"]+)",\s*\w+((?:,\s*[^,;]+?)*),\s*NULL\)'

PIECES = [
    b"{", b"}", b"(", b")", b"[", b"]", b"|", b"---", b";", b"'", b'"', b"\\", b"`", b"#*", b"*#", b"#", b":", b":=",
    b"=", b"?", b"!", b".", b"...", b"0c", b"0x", b"1e", b"\n", b"\r", b"\0", b"\xc3\xa9", b"->", b".>", b"@>", b"@", b"==", b"-",
    b'"{', b'}"', b"{ [", b"] |", b"if", b"else", b"~", b"~>",
]  # fmt: skip


# Loads what's only there once something needs it. Nobody reads from the line, and its server never says anything
LIBRARY = """Database
error := { rescue { e | Nil }; Connection.open('127.0.0.1', 1) }
error()
deaf_line := { | ConnectionLine.new }
line := ConnectionLine.new
server := Nil
port := 0
# Two programs can bind the same port at once, and only one of them can listen. A socket can't be bound twice
find_port := { |
    rescue { e | find_port() }
    server = Socket.new
    port = 20000 + (RandomNumberGenerator.new.nextFloat * 30000).floor
    server.bind(IpAddress.new('127.0.0.1'), port)
    server.listen
}
find_port()
line.look_up('127.0.0.1', port)
line.try_next
"""


def run(directory, name, program):
    """Returns the exit status, what was written to stderr, and the number of the last step that started."""
    path = os.path.join(directory, name)

    with open(path, "w") as file:
        file.write(program)

    env = {**os.environ, "ASAN_OPTIONS": "detect_leaks=0:allocator_may_return_null=1:max_allocation_size_mb=300"}

    try:
        done = subprocess.run(
            [madi, "-l", lib, path], stdin=subprocess.DEVNULL, capture_output=True, timeout=60, cwd=directory, env=env
        )
        status, err = done.returncode, done.stderr
    except subprocess.TimeoutExpired as late:
        status, err = "never ended", late.stderr or b""

    err = err.decode("latin1")
    steps = re.findall(r"@@(\d+)$", err, re.M)
    return status, err, int(steps[-1]) if steps else None


def find_crashes(directory, name, steps, write_program):
    """Goes on after each crash, since there can be more."""
    crashes = []

    while steps:
        status, err, last = run(directory, name, write_program(steps))

        if status == 0:
            break

        # Not in one of the steps, so the program itself is wrong
        if last is None:
            return crashes + [(status, err[-2000:], "before the first step")]

        summary = re.search(r"SUMMARY.*|BUG.*|NYI.*|Unable.*|.*Assertion.*", err)
        crashes.append((status, summary[0] if summary else err[-300:], steps[last]))
        steps = steps[last + 1 :]

    return crashes


def list_calls():
    calls, seen = [], set()

    for path in sorted(glob.glob(root + "/src/*.c") + [root + "/src/ext/database.c", root + "/src/ext/connection.c"]):
        with open(path) as file:
            source = file.read()

        for who, name, types in re.findall(REGISTRATION, source):
            if who not in RECEIVERS or name in SKIPPED or (who, name) in SKIPPED_WITH:
                continue

            seen.add(who)
            fitting = [RECEIVERS.get(kind.strip().replace("vm->t_", ""), []) for kind in types.split(",")[1:]]

            for receiver in RECEIVERS[who]:
                if len(fitting) < 2:
                    all_args = itertools.product(*[values + ARGUMENTS for values in fitting])

                else:
                    # Mostly fitting ones, since nothing gets called with the others
                    all_args = [
                        [random.choice(values if values and random.random() < 0.6 else ARGUMENTS) for values in fitting]
                        for _ in range(40)
                    ]

                for args in all_args:
                    if re.fullmatch(r"[A-Za-z_]\w*[!?]?", name):
                        calls.append((receiver, f"x.{name}({', '.join(args)})"))

                    elif len(args) == 1:
                        calls.append((receiver, f"x {name} {args[0]}"))

    # Otherwise this could stop looking at a type without anyone noticing
    if seen != set(RECEIVERS):
        sys.exit(f"Found no methods of {', '.join(sorted(set(RECEIVERS) - seen))}")

    # Some also get a value that isn't there yet, or get used through a name with a call in it
    calls += [(f"~nap({receiver})", call) for receiver, call in random.sample(calls, len(calls) // 10)]
    calls += [(receiver, "@" + call) for receiver, call in calls if receiver.startswith("~")]
    random.shuffle(calls)
    return calls


# Loads the library first, since something like String._also(True) breaks looking for it
def write_calls(steps):
    return LIBRARY + "nap := { v | VirtualMachine.sleep(0); v }\n" + "".join(
        f"f{i} := {{ | rescue {{ e | Nil }}; x := {receiver}; {call}; x.toCode; x.size; GarbageCollector.collect! }}\n"
        f"STDERR.write('@@{i}' ++ Newline)\nf{i}()\n"
        for i, (receiver, call) in enumerate(steps)
    )


def change(sources):
    source = random.choice(sources)
    start = random.randrange(len(source))
    code = bytearray(source[start : start + random.randrange(5, 300)])

    for _ in range(random.randrange(6)):
        at, kind = random.randrange(len(code) + 1), random.random()

        if kind < 0.5:
            code[at:at] = random.choice(PIECES)

        elif kind < 0.8:
            del code[at : at + random.randrange(1, 5)]

        else:
            code[at:at] = bytes([random.randrange(256)])

    return bytes(code)


def write_parses(steps):
    names = ", ".join(f"'{name}'" for name, _ in steps)
    return f"""parse := {{ name |
    rescue {{ e | Nil }}
    f := File.new(name)
    f.open('r')
    code := f.readAll
    f.close!
    Madi._read(code)
    Madi.parse(code)
}}
names := [{names}]
names.size.times {{ i | STDERR.write('@@' ++ i.toString ++ Newline); parse(names.at(i)) }}
"""


def main():
    random.seed(seed)
    calls = list_calls()
    jobs = [(calls[i : i + 60], write_calls) for i in range(0, len(calls), 60)]
    sources = []

    for path in sorted(glob.glob(root + "/tests/lang/*.madi")) + [root + "/stdlib/init.madi"]:
        with open(path, "rb") as file:
            sources.append(file.read())

    with tempfile.TemporaryDirectory() as directory:
        for i in range(rounds):
            steps = [(f"{i}-{j}", change(sources)) for j in range(500)]

            for name, code in steps:
                with open(os.path.join(directory, name), "wb") as file:
                    file.write(code)

            jobs.append((steps, write_parses))

        with ThreadPoolExecutor(workers) as pool:
            results = pool.map(lambda job: find_crashes(directory, f"{job[0]}.madi", *job[1]), enumerate(jobs))
            crashes = [crash for result in results for crash in result]

    print(f"Fuzz: {len(calls)} calls and {rounds * 500} pieces of code with seed {seed}, {len(crashes)} crashed")

    for status, summary, step in crashes[:20]:
        print(f"\n{step}\n    {status}: {summary}")

    sys.exit(1 if crashes else 0)


main()
