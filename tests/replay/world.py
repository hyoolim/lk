"""A small model of a program that's running, and of everything that can reach it"""
import math
import os
import random
import sys
from dataclasses import dataclass, replace

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'model'))

import model
from model import OTHER, Block, Function, MadiError, Scope, Thing, TooLong, Writer

MAX_STEPS = 6000
BLOCK = Block([], None, [], ('value', None))
FILE = 'shop.madi'

# What every program starts with, so it can print any value
START = '''OURS := ['below', 'e0', 'e1', 'e2', 'e3', 'e4', 'e5', 'e6', 'e7', 'e8']
code := { v |
    v.is?(List) ? { '[' ++ v.map { i | code(i) }.join(', ') ++ ']' } ! { v.to_code }
}
say := { v | print(code(v)); v }
Ours := type(Error) { }
about := { e | OURS.contains?(e.message) ? { e.message } ! { 'an error' } }
'''
START_NAMES = ['OURS', 'Ours', 'code', 'say', 'about', 'Add', 'Buy']
SITE = 'https://x.com/'


# Code from before a { in double quotes had a meaning, the same code now, and what it is
BRACES = [
    ('"a{b}"', '"a\\{b}"', 'a{b}'),
    ('"{"', '"\\{"', '{'),
    ('"}{{"', '"}\\{\\{"', '}{{'),
    ('"\\{x1}"', '"\\{x1}"', '{x1}'),
    ('"{x1 ++ \\"}\\"}"', '"\\{x1 ++ \\"}\\"}"', '{x1 ++ "}"}'),
    ('\'"{x1}"\'', '\'"{x1}"\'', '"{x1}"'),
    ('[0c", 0c{].size.to_string ++ "{x1}"', '[0_c", 0_c{].size.to_string ++ "\\{x1}"', '2{x1}'),
    ('"a" #* "{ *# ++ "{"', '"a" #* "{ *# ++ "\\{"', 'a{'),
    ('"{" ++ "" ++ "{}"', '"\\{" ++ "" ++ "\\{}"', '{{}'),
]


def quote(s):
    return "'" + s.replace('\\', '\\\\').replace("'", "\\'").replace('\n', '\\n') + "'"


# The same numbers as the generator in Madi, which is a Mersenne Twister
class Randoms:
    states = {}

    def __init__(self, seed):
        seed &= 0xffffffff

        if seed not in self.states:
            mt = [seed]
            for i in range(1, 624):
                mt.append((1812433253 * (mt[-1] ^ (mt[-1] >> 30)) + i) & 0xffffffff)
            self.states[seed] = tuple(mt) + (624,)

        self.r = random.Random()
        self.r.setstate((3, self.states[seed], None))

    def below(self, limit):
        n = limit
        while n >= limit:
            n = math.floor(self.r.getrandbits(32) * (1.0 / 4294967295.0) * limit)
        return n


# The code of a program: statements for the model, and the same as text
# As a gibo 1 called them
def with_old_names(code):
    for old, new in [('writeLine', 'print'), ('toString', 'to_string'), ('toCode', 'to_code'), ('startsWith', 'starts_with?'), ('raise', 'throw'), ('rescue', 'catch')]:
        code = code.replace(new, old)

    code = code.replace('??', '|||')

    return code


class Program:
    def __init__(self, body, types, is_old=False):
        self.body, self.types, self.is_old = body, types, is_old
        self.text, self.old_text = self.write(Writer2()), with_old_names(self.write(Writer2(True)))
        self.rules = [e for e in body if e[0] == 'formerly']

    def write(self, writer):
        text = START

        for name, fields in self.types.items():
            fields = '; '.join(f'{n} : Integer' + ('' if v is None else f' = {v}') for n, v in fields.items())
            text += f'{name} := action {{ {fields} }}\n'

        return text + ''.join(writer.code(e, 0) + '\n' for e in self.body)


@dataclass(frozen=True)
class Code:
    """A program with other values and blocks for some of its names"""
    program: Program
    values: tuple = ()
    actions: tuple = ()

    def using(self, values, actions):
        def merged(old, new):
            names = [n for n, _ in new]
            return tuple(o for o in old if o[0] not in names) + tuple(new)
        return replace(self, values=merged(self.values, values), actions=merged(self.actions, actions))


@dataclass
class Timer:
    start: float
    seconds: float
    action: Function
    count: int = 0

    def due(self):
        return self.start + (self.count + 1) * self.seconds


@dataclass(frozen=True)
class Step:
    kind: str
    name: str
    time: float
    what: object = None
    asks: tuple = ()

    # The code that it was made with, if that isn't what the recording has
    made_with: object = None

    # The rules that it would have broken, so it was undone
    refused: str = ''

    def is_about(self, name):
        word = self.name.split(' ')[0]
        return self.kind == 'do' and word == name or self.kind == 'click' and name in (self.name, self.name.split('=')[0])


class Session(model.Machine):
    """A program that's running, and everything that reached it"""

    def __init__(self, seed, time, code, web=None, budget=None, draws=False, past=None):
        super().__init__()
        self.budget = budget or [MAX_STEPS]
        self.is_strict = not code.program.is_old
        self.seed, self.time, self.start_time, self.code, self.web = seed, time, time, code, web
        self.handlers, self.timers, self.clicks, self.ticks = {}, [], 0, 0
        self.is_quiet, self.is_checking, self.ids, self.kept = False, False, {}, []
        self.scope = Scope(None, None, True)
        self.randoms = Randoms(seed)
        self.asked, self.early, self.here, self.asked_before = {}, {}, [], None
        self.asks, self.start_asks = [], []
        self.draws, self.past, self.history, self.is_ticking, self.records = draws, past, 0, False, []
        self.promises, self.standing, self.broken = {}, {}, []
        self.start()
        self.finish()

    # Running the code
    def start(self):
        ended = None

        try:
            for e in self.code.program.body:
                self.do(e, self.scope)
        except MadiError as error:
            ended = error

        # The program is a block that ends here, before anything happens
        ended = self.run_finals(self.scope, ended)

        if ended:
            raise ended

        self.start_handlers, self.start_timers = dict(self.handlers), list(self.timers)
        self.start_asks = list(self.asks) if self.asked_before is None else self.start_asks

    # What a language prints after every step
    def draw(self):
        if self.draws and not self.is_quiet:
            x1 = self.scope.names['x1']
            self.said.append(f'# {"Nil" if x1 is None else x1}\n')

    def do(self, e, s):
        self.budget[0] -= 1

        if self.budget[0] < 0:
            raise TooLong

        return getattr(self, 'do_' + e[0])(s, *e[1:])

    def do_say(self, s, e):
        value = self.do(e, s)
        self.is_quiet or self.said.append(model.text(value) + '\n')
        return value

    def do_part(self, s, e):
        value = self.do(e, s)
        self.is_quiet or self.said.append(model.text(value) + ' ')

    def do_define(self, s, name, e, hides=False):
        value = super().do_define(s, name, e)
        given = dict(self.code.values)

        # Another start for a variable of the program
        if s is self.scope and name in given:
            value = s.names[name] = copy(given[name])

        return value

    def do_take(self, s, names, rest, e):
        value = super().do_take(s, names, rest, e)

        if s is self.scope:
            s.names.update({n: copy(v) for n, v in self.code.values if n in names or n == rest})

        return value

    def do_maker(self, s, name, start, step):
        super().do_maker(s, name, start, step)
        s.names['make_' + name] = Function(BLOCK, s, True)
        s.names[name].place = name, step

    def do_braces(self, s, i):
        return BRACES[i][2]

    def do_now(self, s):
        return math.floor(self.time * 8) % 97

    def do_random(self, s, limit):
        return self.randoms.below(limit)

    def do_id(self, s, name):
        value = s.find(name).names[name]
        return self.ids.setdefault(id(value), (len(self.ids) + 1, value))[0]

    def do_on(self, s, name, block):
        given = dict(self.code.actions)
        self.handlers[name] = Function(given[name], self.scope, True) if name in given else Function(block, s, True)

    def do_every(self, s, seconds, block):
        self.timers.append(Timer(self.time, seconds, Function(block, s, True)))

    def do_fetch(self, s, e, block):
        action = Function(block, s, True)
        value = self.do(e, s)
        address = SITE + ('Nil' if value is None else str(value))

        if self.is_checking:
            raise MadiError(OTHER)

        if self.asked_before is not None:
            for ask in self.asked_before:
                if ask[1] == address:
                    self.asked_before.remove(ask)
                    self.start_asks.append(ask)
                    if self.asked.get(ask[0]) is not None:
                        self.asked[ask[0]] = action
                    return None

        number = self.web.send(address)
        self.asks.append((number, address))

        if self.asked_before is not None:
            self.start_asks.append((number, address))

        self.asked[number] = action

        if number in self.early:
            self.here.append(number)

    do_fetch_here = do_fetch

    def do_reply(self, s):
        return s.names['r'].fields['body']

    def do_promise(self, s, kind, name, block):
        self.promises[name] = kind, Function(block, s, True), self.history == 0 or self.is_quiet

    def do_formerly(self, s, name, block):
        pass

    def do_keep(self, s, name):
        s.find('rs').names['rs'].append(s.names[name])

    def do_kept(self, s, field):
        return [record.fields.get(field) for record in s.find('rs').names['rs']]

    def do_past(self, s, _, change, name):
        if self.past is None or self.history == 0 or self.is_quiet or self.is_checking:
            raise MadiError(OTHER)

        # Each one starts the program again, and they can ask about theirs too
        self.budget[0] -= 400
        outcome = self.past(self, change)

        if outcome.problem() or name not in outcome.session.scope.names:
            raise MadiError(OTHER)

        return copy(outcome.session.scope.names[name])

    def record(self, name, given):
        fields = self.code.program.types[name]
        record = Thing(name, None, {n: given.get(n, v) for n, v in fields.items()})
        self.records.append(record)
        return record

    # Steps
    def wait(self, until, is_before=False):
        while True:
            due = [t for t in self.timers if t.due() <= until]

            if not due:
                break

            # The first one of those at the same time
            timer = min(due, key=lambda t: t.due())

            if is_before and timer.due() == until:
                break

            self.time = timer.due()
            timer.count += 1
            self.ticks += 1
            self.randoms = Randoms(self.seed - self.ticks)
            self.is_ticking = True
            self.call(timer.action, [], 'timer')
            self.give_early()
            self.check('timers')
            self.is_ticking = False

        self.time = until

    def knows(self, step):
        if step.kind == 'do':
            return step.what[0] in self.handlers
        return step.kind != 'click' or step.name in self.handlers or step.name.split('=')[0] in self.handlers

    def step(self, step, number=None):
        self.asks = []
        self.wait(step.time)

        if step.kind in ('click', 'do', 'run', 'block'):
            before = self.clicks

            if number is not None:
                self.clicks = 1000000 + number

            if step.kind != 'block':
                self.clicks += 1

            self.randoms = Randoms(self.seed + self.clicks)
            self.act(step)

            if number is not None:
                self.clicks = before

        elif step.kind == 'code':
            self.change(replace(self.code, program=step.what), 'step')

        elif step.kind == 'reply':
            self.reply(*step.what)

        self.finish()

    def reply(self, number, reply):
        if self.asked.get(number) is None:
            self.early[number] = reply
        else:
            self.give(number, reply)

    # An answer that nobody recorded isn't a step
    def suppose(self, number, reply):
        self.reply(number, reply)
        self.finish()
        self.history -= 1

    def finish(self):
        self.give_early()
        self.check('step')
        self.draw()
        self.history += 1

    # What has to be so after every step and timer. A rule that's broken only counts again after it was fine
    def check(self, how):
        # A rule can make another one, which is checked right after
        i = 0
        while i < len(self.promises):
            name = list(self.promises)[i]
            kind, action, _ = self.promises[name]
            i += 1
            self.is_checking = True
            result = self.call(action, [], 'rule')
            self.is_checking = False

            if not isinstance(result, bool):
                raise MadiError(OTHER)

            if kind == 'eventually':
                if result:
                    self.standing[name] = 'happened'
            elif result == (kind == 'always'):
                self.standing[name] = None
            elif self.standing.get(name) != 'broken':
                self.standing[name] = 'broken'
                self.broken.append((name, self.history, how))

    def pending(self):
        return [n for n, (kind, _, _) in self.promises.items() if kind == 'eventually' and self.standing.get(n) != 'happened']

    def act(self, step):
        if step.kind == 'run':
            self.do(step.what, self.scope)
        elif step.kind == 'block':
            self.call(Function(step.what, self.scope, True), [], 'block')
        elif step.kind == 'do':
            name, fields = step.what
            self.call(self.handlers[name], [self.record(name, dict(fields))], 'do')
        elif step.name in self.handlers:
            self.call(self.handlers[step.name], [], step.name)
        else:
            name, text = step.name.split('=', 1)
            self.call(self.handlers[name], [text], name)

    def call(self, function, args, name, this=None, rescues=None, is_final=False):
        # A block that doesn't need what happened
        if name == 'do' and not function.cases[0].params:
            args = []
        return super().call(function, args, name, this, rescues, is_final)

    def skip(self, step, counts):
        self.wait(step.time)

        if counts and step.kind in ('click', 'do', 'run'):
            self.clicks += 1

        self.finish()

    # What a step from a recording with other code is now. Every rule that the other code didn't have yet counts once.
    # If nothing knows the name then, all of them do
    def carry(self, step, recorded):
        recorded = step.made_with or recorded
        rules = self.code.program.rules

        if step.kind not in ('click', 'do') or not any(step.is_about(r[1]) for r in rules):
            return step

        def follow(had):
            nonlocal step
            for i, (_, name, block) in enumerate(rules):
                is_new = sum(r[1] == name for r in rules[:i + 1]) > sum(r[1] == name for r in had)
                if step and is_new and step.is_about(name):
                    step = self.follow(step, block)

        if recorded.text != self.code.program.text:
            follow(recorded.rules)

        for _ in rules:
            if step and not self.knows(step):
                follow([])

        return step

    def follow(self, step, block):
        self.wait(step.time)
        self.randoms = Randoms(self.seed + self.clicks + 1)

        if step.kind == 'do':
            old = Thing('old', None, dict(step.what[1]))
        else:
            old = step.name.split('=', 1)[1] if '=' in step.name else ''

        value = self.call(Function(block, self.scope, True), [old] if block.params else [], 'formerly')

        if value == []:
            return None
        if isinstance(value, str) and step.kind == 'click':
            return replace(step, name=value)
        if isinstance(value, str):
            value = value, dict(step.what[1])
        elif value[1] is None:
            value = value[0], old.fields if step.kind == 'do' else {}
            fields = self.code.program.types[value[0]]
            value = value[0], {n: value[1].get(n, v) for n, v in fields.items()}
        return replace(action_step(step.time, *value), made_with=step.made_with, refused=step.refused)

    def do_change_old(self, s, name, e):
        s.names['old'].fields[name] = self.do(e, s)

    def do_become(self, s, name, fields):
        if fields is None:
            return name, None
        types = self.code.program.types[name]
        return name, {n: self.do(fields[n], s) if n in fields else v for n, v in types.items()}

    def give(self, number, reply):
        action, self.asked[number] = self.asked[number], None
        self.randoms = Randoms(self.seed + number * 1000003)
        self.call(action, [Thing({}, None, {'body': reply})], 'reply')

    def give_early(self):
        while self.here:
            number = self.here.pop(0)
            self.give(number, self.early[number])

    # Other code. A variable that's still how it started gets the new start, and what a step changed stays
    def fresh(self, code):
        web = self.web and Unsent()
        return Session(self.seed, self.start_time, code, web, self.budget)

    # With a mistake in it, the rules are the ones from before too
    def change(self, code, how):
        before = self.promises, self.standing, list(self.broken)

        try:
            self.change_to(code, how)
        except MadiError:
            self.promises, self.standing, self.broken = before
            raise

    def change_to(self, code, how):
        base, new = self.fresh(self.code), self.fresh(code)
        moved = []

        for name, value in self.scope.names.items():
            is_new = name not in base.scope.names
            start = None if is_new else state(base, base.scope.names[name])

            if is_new or state(self, value) != start:
                moved.append(name)
                if not is_new and name in new.scope.names and not isinstance(value, Function):
                    if state(new, new.scope.names[name]) != start and name not in self.kept:
                        self.kept.append(name)

        def has_moved(mine, theirs):
            return state(self, mine) != state(base, theirs)

        counting = [n for n in self.start_handlers if has_moved(self.handlers[n], base.handlers[n])]
        old_names, old_handlers, old_timers = self.scope.names, self.handlers, self.timers
        old_start, old_start_timers = self.start_handlers, self.start_timers
        moved_timers = [t for t, b in zip(old_start_timers, base.timers) if has_moved(t.action, b.action)]
        now = self.time

        # The same scope, so functions from before see the new variables
        self.scope.names, self.handlers, self.timers, self.code = {}, {}, [], code
        self.asked_before, self.start_asks = list(self.start_asks) if self.web else [], []
        old_promises, old_standing, self.promises, self.standing = self.promises, self.standing, {}, {}
        self.is_quiet, self.time, self.randoms = True, self.start_time, Randoms(self.seed)
        self.start()
        self.time, self.asked_before = now, None

        # Records from before get the type of the same name
        for record in self.records:
            fields = code.program.types[record.methods]
            record.fields = {n: record.fields.get(n, v) for n, v in fields.items()}

        for name in moved:
            if name in self.scope.names:
                self.scope.names[name] = old_names[name]

        given = dict(code.actions)

        for name, old in old_handlers.items():
            is_there = name in self.handlers

            if old_start.get(name) is old:
                stays = name in counting and is_there and name not in given
            else:
                stays = name not in given or not is_there
            if stays:
                self.handlers[name] = old

        left, timers = list(old_start_timers), []

        for t in self.timers:
            was = next((o for o in left if o.seconds == t.seconds), None)

            if was is None:
                t.start = now
                timers.append(t)
                continue

            left.remove(was)
            t.start, t.count = was.start, was.count

            if any(m is was for m in moved_timers):
                t.action = was.action
            if any(o is was for o in old_timers):
                timers.append(t)

        self.timers = timers + [o for o in old_timers if not any(o is t for t in old_start_timers)]

        # What broke or happened stays that way, and a rule that a step made is still there
        for name, promise in old_promises.items():
            if name not in self.promises and not promise[2]:
                self.promises[name] = promise

        self.standing = {n: old_standing.get(n) for n in self.promises}
        self.check(how)
        self.is_quiet = False


class Unsent:
    def __init__(self):
        self.count = 0

    def send(self, address):
        self.count += 1
        return self.count


# Takes the requests of a changed program, which can only get the replies that were saved
class Saved:
    def __init__(self, steps, raises=False):
        self.left, self.missing, self.raises = [a for s in steps for a in s.asks], [], raises

    def send(self, address):
        for ask in self.left:
            if ask[1] == address:
                self.left.remove(ask)
                return ask[0]

        self.missing.append(address)

        if self.raises:
            raise MadiError(OTHER)

        return -len(self.missing)


def action_step(time, name, fields):
    text = ','.join(f'"{n}":{v}' for n, v in fields.items())
    return Step('do', f'{name} {{{text}}}', time, (name, tuple(fields.items())))


def copy(v):
    return [copy(i) for i in v] if isinstance(v, list) else v


def state(session, v, seen=()):
    """Everything a step could have changed in a value, so that two can be compared"""
    if any(v is s for s in seen):
        return 'again'
    if isinstance(v, list):
        return [state(session, i, seen + (v,)) for i in v]
    if isinstance(v, Function):
        around, s = [], v.scope
        while s is not None and s is not session.scope:
            around.append('again' if any(s is x for x in seen) else sorted(
                (n, repr(state(session, x, seen + (v, s)))) for n, x in s.names.items()))
            s = s.parent
        return [getattr(v, 'place', None) or [id(b) for b in v.cases], around]
    if isinstance(v, Thing) and isinstance(v.fields, list):
        return 'a type'
    if isinstance(v, Thing):
        return ['thing', {n: state(session, x, seen + (v,)) for n, x in v.fields.items()}]
    return repr(v)


class Writer2(Writer):
    def __init__(self, is_old=False):
        self.is_old = is_old

    def sign(self, sign):
        return sign.rstrip('*') if self.is_old else sign

    def after(self, e, call):
        return f'{e} ->{call}' if self.is_old else super().after(e, call)

    def code(self, e, d):
        kind, *r = e

        if kind == 'braces':
            return BRACES[r[0]][0 if self.is_old else 1]

        if kind == 'part':
            return f'write(code({self.code(r[0], d)}), " ")'
        if kind == 'now':
            return '((now * 8).floor % 97)'
        if kind == 'random':
            return f'random({r[0]})'
        if kind == 'id':
            return f'{r[0]}._id' if self.is_old else f'{{ | n := 0; {r[0]}.do {{ n = ._id }}; n }}()'
        if kind == 'on':
            return f"on({r[0] if r[0] in ('Add', 'Buy') else quote(r[0])}) {self.block(r[1], d)}"
        if kind == 'every':
            return f'every({r[0]}) {self.block(r[1], d)}'
        if kind == 'fetch':
            return f'fetch("{SITE}" ++ {self.code(r[0], d)}.to_string) {self.block(r[1], d)}'
        if kind == 'fetch_here':
            last = self.code(r[1].last, d)

            # Nothing uses it here, which is only fine for a call
            if last.startswith('(') or r[1].last[0] in ('value', 'text', 'braces', 'items', 'field'):
                last = f'code({last})'

            lines = [f'r := fetch("{SITE}" ++ {self.code(r[0], d)}.to_string)'] + [self.code(e, d) for e in r[1].body] + [last]
            return ('\n' + '    ' * d).join(lines)
        if kind == 'reply':
            return 'r.body'
        if kind == 'formerly':
            return f'formerly({quote(r[0])}) {self.block(r[1], d)}'
        if kind == 'promise':
            return f'{r[0]}({quote(r[1])}) {self.block(r[2], d)}'
        if kind == 'change_old':
            return f'old.{r[0]} {":=" if r[0] == "m" else "="} {self.code(r[1], d)}'
        if kind == 'become':
            fields = '; '.join(f'{n} = {self.code(e, d)}' for n, e in (r[1] or {}).items())
            return r[0] if r[1] is None else f'{r[0]} {{ {fields} }}'
        if kind == 'keep':
            return f'rs.push!({r[0]})'
        if kind == 'kept':
            return f'rs.map {{ v | v.{r[0]} }}'
        if kind == 'past':
            return f'past{r[0]} .{r[2]}'
        return super().code(e, d)
