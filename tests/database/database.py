#!/usr/bin/env python3
"""Checks that the database of a program always has what the program thinks it has.

Makes random programs that keep some numbers in a database and in variables too. A rule compares the two after every
step, so whatever puts back only one of them breaks it: refused steps, errors in a change, other code, timers and calls
that wait. It records them with madi record on a real file, twice, and changes the code in between. Then it replays the
recordings, looks at pasts with something else in them, and lets madi try loose.

Usage: database.py path/to/madi path/to/stdlib [seed] [count] [address of a server]

With an address such as postgres://test:test@localhost/test, each program gets a new database there instead of a file.
"""
import os
import random
import re
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

# The one that checks memory needs so much longer that its timers would never catch up
SLOW = 10 if 'asan' in sys.argv[1] else 1
NAMES = ['a', 'b', 'c']
START = '''Row := type {{ k : String; v : Integer }}
database.run('create table if not exists t (k varchar(9) primary key, v integer check (v < 60))')
if(database.first(Integer, 'select count(*) from t') == 0) {{ database.run("insert into t values ('a', {a}), ('b', {b}), ('c', 0)") }}
extra := database.run('{extra}').rows
get := {{ k | database.first(Integer, 'select v from t where k = ?', k) }}
a := get('a')
b := get('b')
c := get('c')
put := {{ k, v | database.run('update t set v = ? where k = ?', v, k) }}
all := {{ | database.all(Row, 'select * from t order by k').map {{ r | r.v }} }}
always('the same') {{ all() == [a, b, c] }}
'''


# The seconds since 1970, and a place for programs of each kind
SECONDS = {
    'file': "unixepoch('now')",
    'postgres': 'floor(extract(epoch from now()))::int',
    'mysql': 'unix_timestamp()',
    'sqlserver': "datediff(second, '1970-01-01', sysutcdatetime())",
}
KIND_LIBRARY = {'postgres': 'Postgres', 'mysql': 'MySQL', 'sqlserver': 'SqlServer'}
SERVER = sys.argv[5] if len(sys.argv) > 5 else None
KIND = SERVER.split(':')[0] if SERVER else 'file'


class Maker:
    def __init__(self, r):
        self.r = r

    def value(self):
        r = self.r
        name = r.choice(NAMES)
        return r.choice([str(r.randrange(20)), name, f'{name} + {r.randrange(1, 5)}', f"get('{name}') - {r.randrange(4)}", f'random({r.randrange(1, 9)})',
            "database.first(Integer, 'select count(*) from t where v > ?', " + name + ')',
            f'database.first(Integer, "select {SECONDS[KIND]}") - now.floor + ' + name])

    def put(self, end):
        name = self.r.choice(NAMES)
        return f"{name} = {self.value()}{end}put('{name}', {name})"

    # Changes several. If one of them fails, the variables get what the database has
    def change(self, end, depth=0):
        r = self.r
        inside = []

        for _ in range(r.randrange(1, 4)):
            kind = r.randrange(8)
            if kind == 0:
                inside.append(f"if({r.choice(NAMES)} > {r.randrange(12)}) {{ raise('no') }}")
            elif kind == 1 and depth < 2:
                inside.append(self.change(end, depth + 1))
            elif kind == 2:
                inside.append("put('a', 60 + b * b)")
            else:
                inside.append(self.put(end))

        again = '; '.join(f"{n} = get('{n}')" for n in NAMES)
        return f'once {{ rescue {{ e | {again}; writeLine(e.message) }}; database.change {{ {"; ".join(inside).replace(end, "; ")} }} }}{end}{again}'

    def body(self, end, waits=True):
        r = self.r
        lines = []

        for _ in range(r.randrange(1, 4)):
            kind = r.randrange(7)
            if kind < 3:
                lines.append(self.put(end))
            elif kind < 5:
                lines.append(self.change(end))
            elif kind == 5:
                lines.append('writeLine(all(), a)')
            elif waits:
                lines.append(f'sleep({r.choice([0.002, 0.01, 0.03])}){end}' + self.put(end))

        return lines or ['writeLine(all())']

    def program(self, start):
        r = self.r
        end = '\n    '
        text = start.format(a=r.randrange(9), b=r.randrange(9), extra=r.choice([
            'select 1', "update t set v = v where k = \\'a\\'", 'create table if not exists u (x integer)', 'delete from t where v > 100']))

        for name in ['x'] + r.sample(['y', 'z'], r.randrange(1, 3)):
            text += f"on('{name}') {{{end}" + end.join(self.body(end)) + '\n}\n'
        for _ in range(r.randrange(3)):
            text += f'every({r.choice([0.02, 0.05, 0.11]) * (10 if SERVER else SLOW)}) {{{end}' + end.join(self.body(end, False)) + '\n}\n'

        # Rules that some steps break, about either of them
        for i in range(r.randrange(1, 4)):
            name = r.choice(NAMES)
            kind = r.choice([f"get('{name}')", name, "database.first(Integer, 'select sum(v) from t') // 3"])
            text += f"never('big {i}') {{ {kind} > {r.randrange(9, 18)} }}\n"
        if r.random() < 0.2:
            text += f"on('old') {{ writeLine(past.size) }}\n"
        if r.random() < 0.3:
            text += f"later := {{ | sleep(0.02); {self.put('; ')} }}\n~later()\n"

        # SQL Server says that in another way
        if KIND == 'sqlserver':
            text = re.sub(r"'create table if not exists (\w+) ", r'''"if object_id('\1') is null create table \1 ''', text)
            text = re.sub(r"(create table .*\))'\)", r'\1")', text)
        return text


PASTS = '''
text := File.new('{file}')
text.open('r')
p := Replay.past(text.readAll)
look := {{ name, q |
    if(q.broken.any? {{ b | b.rule == 'the same' }}) {{ writeLine(name, ' is not the same') }}
    q.printed
}}
look('it', p)
1.to(p.size).each {{ i | look('without ' ++ i.toString, p.without(i)); look('from ' ++ i.toString, p.from(i).add('x')) }}
look('at', p.at(p.size // 2))
other := File.new('other.madi')
other.open('r')
look('other', p.with_code(other.readAll))
writeLine('done')
'''


def check(madi, lib, seed, folder):
    r = random.Random(seed)
    maker = Maker(r)
    folder = os.path.join(folder, str(seed))
    os.mkdir(folder)
    programs = [maker.program(START) for _ in range(3)]
    log = []

    def write(name, text):
        with open(os.path.join(folder, name), 'w') as f:
            f.write(text)

    def run(*args):
        done = subprocess.run([madi, '-l', lib, *args], cwd=folder, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=600)
        return done.returncode, done.stdout.decode()

    def failed(what, output):
        return f'FAILED: program {seed}, {what}\n{output[-3000:]}\n' + '\n--- other code:\n'.join(programs)

    write('other.madi', programs[2])
    place = 'p.db'

    if SERVER:
        place = f'{SERVER.rpartition("/")[0]}/p{seed}'
        write('make.madi', f"db := {KIND_LIBRARY[KIND]}.open('{SERVER}')\ndb.run('drop database if exists p{seed}')\ndb.run('create database p{seed}')\n")
        code, said = run('make.madi')
        if code != 0:
            return failed('no database', said)

    for n, name in enumerate(['p.gibo', 'p-2.gibo']):
        write('p.madi', programs[n])
        command = 'run' if r.random() < 0.15 else 'record'
        live = subprocess.Popen([madi, '-l', lib, command, '--database', place, 'p.madi'], cwd=folder, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

        # Real time, so timers and calls that wait come in between
        try:
            for i in range(r.randrange(4, 25)):
                if r.random() < 0.08:
                    # Whole at once, since it's read at any moment
                    write('new.madi', programs[r.randrange(3)])
                    os.replace(os.path.join(folder, 'new.madi'), os.path.join(folder, 'p.madi'))
                live.stdin.write((r.choice(['x', 'x', 'y', 'z', 'old']) + '\n').encode())
                live.stdin.flush()
                time.sleep(r.choice([0, 0, 0.005, 0.02]))
        except BrokenPipeError:
            pass
        try:
            output = live.communicate(timeout=120)[0].decode()
        except BrokenPipeError:
            output = live.stdout.read().decode()
        except subprocess.TimeoutExpired:
            live.kill()
            return failed(f'{command} {n + 1} takes forever', '')
        if 'the same' in output or 'bug' in output or 'Cannot find slot' in output or 'database.madi' in output or 'steps.madi' in output:
            return failed(f'{command} {n + 1}', output)
        if command == 'run':
            break
        code, said = run('replay', name)
        if code != 0 and '! ' not in open(os.path.join(folder, name)).read():
            return failed(f'replay {name}', said)
        if 'bug' in said:
            return failed(f'replay {name}', said)
        if not os.path.exists(os.path.join(folder, name)):
            return failed('no recording', output)
        write('pasts.madi', PASTS.format(file=name))
        code, said = run('pasts.madi')
        if said != 'done\n' and not re.search(r'cannot be known|ended with an error|There is no|stopped at', said):
            return failed(f'pasts of {name}', said)

    if seed % 4 == 0 and SLOW == 1 and not SERVER:
        # It can wait for a day, which is many timers
        write('try.madi', re.sub(r'every\([\d.]+\)', 'every(1000)', programs[2]))
        code, said = run('try', '--count', '30', '--seed', '1', 'try.madi')
        if 'rule: the same' in said:
            return failed('madi try', said)

    return None


def commands(madi, lib, folder):
    """What the commands say when something about the database isn't right"""
    def run(*args):
        done = subprocess.run([madi, '-l', lib, *args], cwd=folder, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=600)
        return done.stdout.decode()

    def write(name, text):
        with open(os.path.join(folder, name), 'w') as f:
            f.write(text)

    write('shop.madi', "database.run('create table if not exists t (n integer)')\non('x') { database.run('insert into t values (1)') }\n")
    write('text.db', 'This is only text, and not a database at all. ' * 100)
    write('bad.madi', "on('x') { writeLine(1) }\ndatabase.run('insert into missing values (1)')\n")
    wanted = [
        (['run', 'shop.madi'], 'name that: madi run --database data.db shop.madi'),
        (['record', '--database', 'text.db', 'shop.madi'], 'Cannot use the database text.db: file is not a database'),
        (['run', '--database', 'no/shop.db', 'shop.madi'], 'Cannot use the database no/shop.db: unable to open'),
        (['record', '--last', '5', '--database', 'a.db', 'shop.madi'], '--last cannot be used with --database yet'),
        (['try', '--database', 'none.db', 'shop.madi'], 'Cannot use the database none.db: There is no such file'),
        (['run', '--database', 'b.db', 'bad.madi'], 'bad.madi: no such table: missing (line 2)'),
        (['try', '--count', '5', 'shop.madi'], 'Nothing broke'),
    ]

    for args, text in wanted:
        said = run(*args)

        if text not in said:
            return f'FAILED: madi {" ".join(args)} should say {text!r}, and said:\n{said}'

    # Nobody else can change it while it's recorded
    live = [subprocess.Popen([madi, '-l', lib, 'record', '--database', 'c.db', 'shop.madi'], cwd=folder, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)]
    live[0].stdin.write(b'nothing\n')
    live[0].stdin.flush()

    while b'no on(' not in live[0].stdout.readline():
        pass

    said = run('record', '--database', 'c.db', 'shop.madi')
    live[0].communicate()
    return None if 'Another program is using the database' in said else f'FAILED: two at once: {said}'


def main():
    madi, lib = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    count = int(sys.argv[4]) if len(sys.argv) > 4 else 60
    count = count // 3 if SLOW > 1 else count
    first = seed * 1000000 if seed < 1000000 else seed

    with tempfile.TemporaryDirectory() as temporary, ThreadPoolExecutor(os.cpu_count()) as pool:
        folder = os.environ.get('DATABASE_OUT') or temporary
        os.mkdir(os.path.join(folder, 'commands'))
        problem = None if SERVER else commands(madi, lib, os.path.join(folder, 'commands'))

        if problem:
            sys.exit(problem)

        problems = [p for p in pool.map(lambda s: check(madi, lib, s, folder), range(first, first + count)) if p]

    for p in problems[:2]:
        print(p)

    if problems:
        print(f'{len(problems)} of {count} programs failed: ' + ', '.join(p.split(',')[0].split()[-1] for p in problems[:20]))
        sys.exit(1)

    print(f'Database: {count} programs with seed {seed} always had the same in both')


if __name__ == '__main__':
    main()
