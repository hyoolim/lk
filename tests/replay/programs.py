"""Makes random programs, and other versions of them"""
import re

from world import BRACES, Program, Writer2, quote
from model import Block, Maker, Place


CLICKS = ['a', 'b', 'c', 'd']


# The names that a statement makes in the scope that it's in
def defined(e):
    if e[0] in ('define', 'function', 'thing'):
        return [e[1]]
    if e[0] == 'take':
        return e[1] + ([e[2]] if e[2] else [])
    if e[0] == 'maker':
        return [e[1], 'make_' + e[1]]
    return []


class Maker2(Maker):
    def __init__(self, r, has_web, has_past, is_old):
        super().__init__(r)
        self.is_old = is_old
        self.can_try = not is_old and r.random() < 0.5
        self.numbers_in_logic = 1 if is_old else self.numbers_in_logic
        self.has_web, self.has_past, self.things_made = has_web, has_past, []

    def in_function(self, p):
        while p is not None:
            if p.is_named:
                return True
            p = p.up
        return False

    def number(self, p, d):
        r = self.r
        k = r.randrange(24)

        if k == 0:
            return ('now',)
        if k in (1, 2):
            return ('random', r.choice((2, 6, 100)))
        if k == 3 and p.lists:
            return ('id', r.choice(p.lists))

        if k == 4 and self.things_made and d > 0:
            name, fields, methods = r.choice(self.things_made)
            if methods and r.random() < 0.6:
                method, size = r.choice(methods)
                return ('send', ('get', name), method, self.args(p, d - 1, size))
            return r.choice((('field', ('get', name), fields[0]), ('add_field', ('get', name), fields[0], ('value', 1))))
        if k in (5, 6) and self.has_past:
            return self.past(p)

        e = super().number(p, d)

        # Nothing to leave at the top of the program
        if e[0] == 'return' and not self.in_function(p) or e[0] == 'leave' and p.up is None:
            return ('value', 1)

        return e

    def block(self, up, d, params=(), size=None, inside=None, is_named=False, *more, **loop):
        b = super().block(up, d, params, size, inside, is_named, *more, **loop)

        if b.last[0] == 'return' and not is_named and not self.in_function(up):
            b.last = ('value', 2)

        return b

    # A value can't be in the text of an old recording
    def text(self, p, d):
        return ('braces', self.r.randrange(len(BRACES))) if self.is_old or self.r.random() < 0.3 else super().text(p, d)

    # It can be left like a function, but is a block for a call
    def handed_over(self, p):
        p.is_block = True

    def past(self, p):
        r = self.r
        name = r.choice(('x1', 'x2'))
        k = r.randrange(5)

        if k == 0:
            n = r.randrange(4)
            return ('past', f'.at({n})', ('at', n), name)
        if k == 1:
            click = r.choice(CLICKS)
            return ('past', f'.without({quote(click)})', ('without', click), name)
        if k == 2:
            n = r.randrange(10)
            return ('past', f'.with {{ x2 = {n} }}', ('with', n), name)
        return ('past', '', None, name)

    def list(self, p, d):
        return ('kept', self.r.choice('ns')) if self.r.random() < 0.1 else super().list(p, d)

    def statement(self, p, d):
        r = self.r
        k = r.randrange(40)

        if k == 0 and d > 0:
            return [self.on(p, d)]
        if k == 1 and d > 0:
            return [self.every(p, d)]
        if k == 7:
            return [self.promise(p)]
        if k == 2:
            return [('part', self.number(p, d))]
        if k in (3, 4, 5, 6) and d > 0 and self.has_web:
            return [self.fetch(p, d)]
        return super().statement(p, d)

    def on(self, p, d, name=None):
        name = name or self.r.choice(CLICKS + ['Add'])

        if name in ('Add', 'Buy'):
            b = self.block(p, d - 1, (), None, self.handed_over, True)
            b.params = ['a']
            b.body.insert(0, ('say', ('sum', '+', ('field', ('get', 'a'), 'n'), ('field', ('get', 'a'), 's' if name == 'Add' else 'm'))))
            if name == 'Add' and self.r.random() < 0.6:
                b.body.insert(0, ('keep', 'a'))
        else:
            b = self.block(p, d - 1, (), None, self.handed_over, True)

            # One that takes text, such as b=12
            if name == 'd':
                b.params = ['t']
                b.body.insert(0, ('say', ('get', 't')))
        return ('on', name, b)

    # What has to be so
    def promise(self, p):
        r = self.r
        one = ('get', r.choice(('x1', 'x2')))
        other = r.choice((('value', r.randrange(12)), ('value', r.randrange(12)), ('get', 'x2'), ('random', 100), self.number(p, 1)))
        test = ('sum', r.choice(('<', '<', '==')), *r.sample((one, other), 2))
        kind = r.choice(('always', 'never', 'eventually'))
        return ('promise', kind, r.choice(('low', 'high', 'sold')), Block([], None, [], test))

    def every(self, p, d):
        return ('every', self.r.choice((0.5, 1, 1.5, 0.7, 2, 3)), self.block(p, d - 1, (), None, self.handed_over, True))

    def fetch(self, p, d):
        b = self.block(p, d - 1, (), None, self.handed_over, True)
        b.params = ['r']
        b.body.insert(0, ('say', ('reply',)))
        e = ('value', self.r.randrange(4)) if self.r.random() < 0.7 else self.number(p, 0)
        return ('fetch', e, b)

    def finished(self, body, types):
        for e in body:
            if e[0] in ('on', 'every') and not hasattr(e[2], 'is_finished'):
                e[2].is_finished = True
                self.without_block(e[2])
        return Program(body, types, self.is_old)

    # What a block at the end does with a reply can also come right after the fetch, which waits then. It means the
    # same as long as nothing else can tell where the block started
    def without_block(self, b):
        fetch = b.body[-1] if b.body else ()

        if self.is_old or fetch[:1] != ('fetch',) or fetch[2].result or self.r.random() < 0.3:
            return

        more = fetch[2]
        mine, theirs = (sum((defined(e) for e in x.body), []) for x in (b, more))

        if set(mine + b.params + ['r']) & set(theirs) or any(e[0] in ('rescue', 'catch', 'finally') for e in b.body + more.body) or 'r' in mine:
            return

        # A block from before the fetch would see the variables that come after it
        if set(re.findall(r'\w+', ' '.join(Writer2().code(e, 0) for e in b.body[:-1]))) & set(theirs):
            return

        b.body[-1], b.last, b.result = ('fetch_here', fetch[1], more), ('value', None), None

    def program(self):
        self.count, self.things_made = 0, []
        p = Place(None)
        body = []

        for name in ('x', 'x', 'l'):
            if name == 'x':
                n = self.name('x', p, p.numbers)
                p.numbers.append(n)
                body.append(('define', n, ('value', self.r.randrange(10))))
            else:
                n = self.name('l', p, p.lists)
                p.lists.append(n)
                body.append(('define', n, ('items', [('one', ('value', self.r.randrange(10)))] * self.r.randrange(3))))

        body.append(('define', 'rs', ('items', [])))

        for _ in range(self.r.randrange(4)):
            body.extend(self.statement(p, 2))
        if p.things and self.r.random() < 0.7:
            name, fields, methods = self.r.choice(p.things)
            self.count += 1
            body.append(('define', f't{self.count}', ('new', name, self.args(p, 0, len(fields)))))
            self.things_made.append((f't{self.count}', fields, methods))
        self.top = p

        for name in self.r.sample(CLICKS + ['Add'], self.r.randrange(2, 6)):
            body.append(self.on(p, 3, name))
        for _ in range(self.r.choice((0, 0, 1, 1, 2))):
            body.append(self.every(p, 2))
        if self.r.random() < 0.3:
            body.extend(self.promise(p) for _ in range(self.r.randrange(1, 4)))
        if self.r.random() < 0.1:
            self.rule(body)
        if self.has_web:
            ask = self.on(p, 2)
            ask[2].body.append(self.fetch(p, 2))
            body[:] = [e for e in body if e[:2] != ask[:2]] + [ask]
        self.top = p
        return self.finished(body, {'Add': {'n': None, 's': 3}, 'Buy': {'n': 1, 'm': 5}})

    # Something has another name now
    def rule(self, body):
        r = self.r
        old = r.choice(CLICKS + ['Add', 'Add', 'Add', 'Buy'])
        new = r.choice(['Add', 'Buy'] if old in ('Add', 'Buy') else ['Add', 'Buy', 'a', 'b', 'd=5'])
        params, first = [], []

        if r.random() < 0.15:
            last = ('items', [])
        elif new not in ('Add', 'Buy'):
            last = ('value', new)
        elif old in ('Add', 'Buy'):
            params, last = ['old'], ('become', new, None)
            if r.random() < 0.7:
                first = [('change_old', 'n', ('sum', '+', ('field', ('get', 'old'), 'n'), r.choice((('value', 1), ('get', 'x1'), ('now',), ('random', 6)))))]
            if old == 'Add' and new == 'Buy' and r.random() < 0.5:
                first.append(('change_old', 'm', ('sum', '-', ('field', ('get', 'old'), 'n'), ('value', 2))))
        else:
            last = ('become', new, {'n': ('value', r.randrange(10))} if new == 'Add' or r.random() < 0.5 else None)

        if r.random() < 0.7:
            body[:] = [e for e in body if e[:2] != ('on', old)]
        if new.split('=')[0] not in [e[1] for e in body if e[0] == 'on']:
            body.append(self.on(self.top, 3, new.split('=')[0]))
        body.append(('formerly', old, Block(params, None, first, last)))

    # Other code for the same program
    def edited(self, program):
        r, body, types = self.r, list(program.body), program.types

        if r.random() < 0.3:
            self.rule(body)
        if r.random() < 0.2:
            types = {**types, 'Add': {'n': None, 's': r.randrange(9), 'u': 9}}

        for _ in range(r.randrange(1, 4)):
            i, k = r.randrange(len(body)), r.randrange(8)
            e = body[i]

            if k < 2:
                simple = [j for j, e in enumerate(body) if e[0] == 'define' and e[2][0] == 'value']
                if simple:
                    j = r.choice(simple)
                    body[j] = ('define', body[j][1], ('value', r.randrange(10)))
            elif k < 4:
                hears = [j for j, e in enumerate(body) if e[0] == 'on']
                if hears:
                    j = r.choice(hears)
                    body[j] = self.on(self.top, 3, body[j][1])
            elif k == 4:
                body.append(self.on(self.top, 3))
            elif k == 5:
                body.append(self.every(self.top, 2))
            elif k == 6 and any(e[0] == 'promise' for e in body):
                body.append(self.promise(self.top))
            elif e[0] in ('on', 'every', 'promise'):
                del body[i]
        return self.finished(body, types)
