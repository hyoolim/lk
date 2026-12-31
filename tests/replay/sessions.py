"""Makes random sessions, and random questions about their pasts"""
import random
from dataclasses import replace

from pasts import *
from programs import Maker2


class Case:
    def __init__(self, seed, can_be_old=True, most=9):
        self.r = r = random.Random(seed)
        self.seed = r.choice((r.randrange(1000), r.randrange(2 ** 31), -r.randrange(2 ** 31)))
        self.most = most
        self.has_web, self.draws = r.random() < 0.4, r.random() < 0.3
        self.is_old = r.random() < 0.3 and can_be_old
        self.refuses = r.random() < 0.6
        self.maker = Maker2(r, self.has_web, r.random() < 0.3, self.is_old)

        while True:
            self.program = self.maker.program()
            if self.record():
                break

        self.queries = []

    def time_after(self, time):
        # Often at the same moment as a timer
        return time + self.r.choice((0, 0.5, 1, 1, 2, 3, self.r.random() * 3, self.r.random() / 1000))

    # Does what someone could do, and writes down what should be in the recording
    def record(self):
        r = self.r
        time = r.choice((100, 1798505322.50705 + r.random(), r.random() * 1000))
        code = Code(self.program)
        self.steps, self.outputs = [Step('start', '', time)], []
        self.error = None

        try:
            session = Session(self.seed, time, code, self.has_web and Unsent(), None, self.draws, self.past)
        except (MadiError, TooLong, RecursionError):
            return False

        self.outputs.append((''.join(session.said), None))
        self.steps[0] = replace(self.steps[0], asks=tuple(session.asks))

        for _ in range(r.randrange(2, self.most)):
            time = self.time_after(time)
            step = self.any_step(session, time)

            if step is None:
                continue

            session.said = []
            session.budget[0] = MAX_STEPS
            error = None

            try:
                session.step(step)
            except MadiError as e:
                error = e.message
            except (TooLong, RecursionError):
                return False

            refused = [n for n, i, how in session.broken if i == len(self.steps) and how == 'step']

            if refused and not error and self.refuses and step.kind in ('click', 'do') and sum(bool(s.refused) for s in self.steps) < 2:
                step = replace(step, refused=', '.join(refused))
                session = self.without_last(session)

                try:
                    session.skip(step, True)
                except MadiError as e:
                    error = e.message
                except (TooLong, RecursionError):
                    return False

            self.steps.append(replace(step, asks=tuple(session.asks)))
            self.outputs.append((''.join(session.said), error))

            if error:
                self.error = error
                return len(self.steps) > 2

        time = self.time_after(time)
        session.said, session.asks = [], []

        try:
            session.wait(time)
            session.finish()
        except (MadiError, TooLong, RecursionError):
            return False

        self.steps.append(Step('end', '', time, None, tuple(session.asks)))
        self.outputs.append((''.join(session.said), None))
        return True

    # Does everything again up to the last step
    def without_last(self, last):
        web = self.has_web and Saved(self.steps)
        session = Session(self.seed, last.start_time, Code(self.program), web, [MAX_STEPS * 10], self.draws, self.past)

        for step in self.steps[1:]:
            session.skip(step, True) if step.refused else session.step(step)

        if web:
            session.web = Unsent()
            session.web.count = sum(len(s.asks) for s in self.steps)

        session.said, session.asks, session.budget[0] = [], [], MAX_STEPS
        return session

    # What a program gets that asks about its own past
    def past(self, session, change):
        entries = tuple(Entry(s) for s in self.steps[:session.history])
        plan = Plan(Code(self.program), entries, session.history - 1, session.time, session.is_ticking)
        return Outcome(self, self.changed(plan, change, session.budget), session.budget)

    def changed(self, plan, change, budget):
        if change is None:
            return plan

        kind, what = change

        if kind == 'with':
            return replace(plan, code=plan.code.using((('x2', what),), ()), edits=without_change(plan, 0, ['x2']))

        if kind == 'at':
            if what > plan.stop:
                raise MadiError(OTHER)
            edits = tuple(e for e in plan.edits if e[0] <= what)
            return replace(plan, stop=what, until=None, is_before=False, has_end=False, edits=edits)

        gone = self.about(plan, what, budget)

        if not gone:
            raise MadiError(OTHER)

        return replace(plan, entries=tuple(replace(e, is_skipped=True) if i in gone else e for i, e in enumerate(plan.entries)))

    # The steps with a name, also when that's what they are called now
    def about(self, plan, name, budget=None):
        now = Outcome(self, plan, budget).steps_now()
        return [i for i in range(1, plan.stop + 1) if plan.entries[i].step.is_about(name) or now[i].is_about(name)]

    def any_step(self, session, time):
        r = self.r
        k = r.randrange(12)

        waiting = [n for n, action in session.asked.items() if action is not None]

        if waiting and r.random() < 0.6:
            number = r.choice(waiting)
            return Step('reply', f'{number} 200', time, (number, 'tea' + str(r.randrange(10))))
        if k == 0:
            return Step('enter', 'amount=' + str(r.randrange(10)), time)
        if k == 1:
            return self.run_step(time)
        if k in (2, 3):
            program = self.maker.edited(session.code.program)
            try:
                session.budget[0] = MAX_STEPS
                session.fresh(Code(program))
            except (MadiError, TooLong, RecursionError):
                return None
            return Step('code', '', time, program)
        return self.click(session, time)

    def click(self, session, time):
        names = sorted(session.handlers)

        if not names:
            return None

        name = self.r.choice(names)

        if name in ('Add', 'Buy'):
            fields = {'n': self.r.randrange(10)}
            if self.r.random() < 0.5:
                fields['s' if name == 'Add' else 'm'] = 7
            return action_step(time, name, fields)

        return Step('click', name + '=' + self.r.choice(('5', 'x y', '1=2')) if name == 'd' else name, time)

    def run_step(self, time):
        top = self.maker.top
        name = self.r.choice(top.numbers[:2])
        e = self.r.choice((('add', name, ('value', 2)), ('say', ('get', name)), ('set', name, ('random', 6)),
            ('push', top.lists[0], ('now',)), ('say', ('braces', self.r.randrange(len(BRACES))))))
        return Step('run', Writer2().code(e, 0), time, e)


class Asker:
    """Makes questions about the past of a case, as Madi code and as a plan"""
    def __init__(self, case):
        self.case, self.r, self.maker = case, case.r, case.maker

        # What someone asks about an old recording is new code, so there they're an error too
        if case.is_old:
            self.maker.numbers_in_logic = 0

        steps = [s for s in case.steps if s.kind != 'end']
        has_end = case.steps[-1].kind == 'end'
        self.first = Plan(Code(case.program), tuple(Entry(s) for s in steps), len(steps) - 1,
            case.steps[-1].time if has_end else None, has_end=has_end)
        self.asked = [('past', self.first)]

    # The code just before a step, if nothing went wrong before it
    def code_at(self, plan, number):
        code, is_fixed = plan.code, plan.is_fixed

        for i in range(1, number + 1):
            for n, change, fixes in plan.edits:
                if n == i:
                    code, is_fixed = change(code), is_fixed or fixes
            if i < number and i <= plan.stop:
                e = plan.entries[i]
                if e.step.kind == 'code' and not e.is_skipped and not is_fixed:
                    code = replace(code, program=e.step.what)
        return code

    def start(self, plan, code):
        # What the replies do that the program gets at once is part of that, and with an error there's nothing to change
        if self.case.has_web and plan.suppose is not None:
            first = Outcome(self.case, Plan(code, plan.entries[:1], 0, suppose=plan.suppose))

            if first.error:
                raise MadiError(first.error)

        return Session(self.case.seed, plan.entries[0].step.time, code, self.case.has_web and Unsent())

    def values(self, plan, number):
        code = self.code_at(plan, number)
        start = self.start(plan, code)
        names = [n for n, v in start.scope.names.items() if type(v) is int]
        lists = [n for n, v in start.scope.names.items() if isinstance(v, list) and n not in [*START_NAMES, 'rs']]

        if self.r.random() < 0.3 and lists:
            name, items = self.r.choice(lists), [self.r.randrange(10) for _ in range(self.r.randrange(3))]
            return f'{name} = {items}', ((name, items),)

        name, n = self.r.choice(names), self.r.randrange(10)

        if self.r.random() < 0.3:
            return f'{name} = {name} + {n}', ((name, start.scope.names[name] + n),)

        return f'{name} = {n}', ((name, n),)

    def action(self, plan, number):
        code = self.code_at(plan, number)
        start = self.start(plan, code)

        if not start.handlers:
            return None

        name = self.r.choice(sorted(start.handlers))
        e = self.maker.on(self.maker.top, 3, name)
        return Writer2().code(e, 0), ((name, e[2]),)

    def change(self, plan):
        r = self.r
        since = r.randrange(plan.stop + 2) if r.random() < 0.5 else 0
        place = f'.from({since})' if since or r.random() < 0.1 else ''
        k = r.randrange(3)

        if k == 2:
            program = self.maker.edited(self.code_at(plan, since).program)
            edits = tuple(e for e in plan.edits if e[0] < since)
            text = f'{place}.with_code({quote(program.text)})'

            if not since:
                return text, replace(plan, code=Code(program), edits=(), is_fixed=True)

            return text, replace(plan, edits=edits + ((since, lambda code: Code(program), True),))

        found = self.values(plan, since) if k == 0 else self.action(plan, since)

        if not found:
            return None

        text, new = found
        values, actions = (new, ()) if k == 0 else ((), new)
        text = f'{place}.with {{ {text} }}'
        edits = without_change(plan, since, [n for n, _ in new])

        if not since:
            return text, replace(plan, code=plan.code.using(values, actions), edits=edits)

        same = [e for e in edits if e[0] == since]
        before = same[0][1] if same else lambda code: code
        mine = (since, lambda code: before(code).using(values, actions), bool(same and same[0][2]))
        edits = sorted([e for e in edits if e[0] != since] + [mine], key=lambda e: e[0])
        return text, replace(plan, edits=tuple(edits))

    def add(self, plan):
        r = self.r
        number = r.randrange(1, plan.stop + 2) if r.random() < 0.6 else plan.stop + 1
        place = f'.from({number})' if number <= plan.stop or r.random() < 0.2 else ''
        before = Outcome(self.case, replace(plan, stop=number - 1, until=None, is_before=False, has_end=False,
            edits=tuple(e for e in plan.edits if e[0] < number)))

        if before.error:
            return None

        end = plan.until if plan.until is not None else plan.entries[plan.stop].step.time
        time = end if number > plan.stop else plan.entries[number].step.time
        k = r.randrange(4)

        if k == 0:
            b = self.maker.block(self.maker.top, 2, (), None, None, True)
            text, step = Writer2().block(b, 0), Step('block', 'a block', time, b)
        elif k == 1 and not place:
            others = [i for i in range(1, plan.stop + 1) if plan.entries[i].step.kind in ('click', 'do', 'enter', 'run')]
            if not others:
                return None
            i = r.choice(others)
            step = Outcome(self.case, plan).steps_now()[i]

            # That gives the step as it's called now, unless a rule left it out
            if step.kind == 'code':
                return None

            text, time, number = f'(past_{len(self.asked)}.steps.at({i - 1}))', step.time, 1
            while number <= plan.stop and plan.entries[number].step.time <= time:
                number += 1
            before = Outcome(self.case, replace(plan, stop=number - 1, until=None, is_before=False, has_end=False,
                edits=tuple(e for e in plan.edits if e[0] < number)))
            if before.error or not before.session.knows(step):
                return None
            return self.insert(plan, number, step), text
        else:
            step = self.case.click(before.session, time)
            if step is None:
                return None
            if step.kind == 'do':
                name, fields = step.what
                types = before.session.code.program.types[name]
                fields = {n: dict(fields).get(n, v) for n, v in types.items()}
                step = action_step(time, name, fields)
                text = f"(past.at(0).{name} {{ {'; '.join(f'{n} = {v}' for n, v in fields.items())} }})"
                if set(fields) != set(self.case.program.types[name]):
                    return None
            else:
                text = f'({quote(step.name)})'
        return self.insert(plan, number, step), f' {text}' if k == 0 else text, place

    def insert(self, plan, number, step):
        step = replace(step, made_with=self.code_at(plan, number).program, asks=(), refused='')
        entries = plan.entries[:number] + (Entry(step, True),) + plan.entries[number:]
        until = plan.until if plan.until is None else max(plan.until, step.time)
        edits = tuple((n + 1 if n > number else n, c, f) for n, c, f in plan.edits)
        return replace(plan, entries=entries, stop=plan.stop + 1, until=until, edits=edits)

    def one(self, plan):
        r = self.r
        k = r.randrange(10)

        if k < 2:
            n = r.randrange(plan.stop + 1)
            edits = tuple(e for e in plan.edits if e[0] <= n)
            return f'.at({n})', replace(plan, stop=n, until=None, is_before=False, has_end=False, edits=edits)

        if k == 2:
            start = plan.entries[0].step.time
            end = plan.until if plan.until is not None else plan.entries[plan.stop].step.time
            time = r.choice((start, end, r.uniform(start, end), plan.entries[r.randrange(plan.stop + 1)].step.time))
            n = 0
            while n < plan.stop and plan.entries[n + 1].step.time <= time:
                n += 1
            edits = tuple(e for e in plan.edits if e[0] <= n or time == end)
            return f'.as_of({time!r})', replace(plan, stop=n, until=time, has_end=plan.has_end and time == end, edits=edits)

        if k == 3 and self.case.has_web:
            return '.suppose { request | Web.Reply { status = 200, body = "milk" } }', replace(plan, suppose='milk')

        if k < 6:
            return self.change(plan)

        if k < 8:
            added = self.add(plan)
            if added is None:
                return None
            new, text, place = added if len(added) == 3 else (*added, '')
            return f'{place}.add{text}', new

        if plan.stop == 0:
            return None

        n = r.randrange(1, plan.stop + 1)
        which = str(n)

        if plan.entries[n].step.kind == 'reply':
            return None

        gone = [n]

        if r.random() < 0.3 and plan.entries[n].step.kind in ('click', 'do'):
            step = plan.entries[n].step
            name = step.name.split(' ')[0] if step.kind == 'do' else step.name.split('=')[0]
            which = quote(name)
            gone = self.case.about(plan, name)
        entries = tuple(replace(e, is_skipped=True) if i in gone else e for i, e in enumerate(plan.entries))
        return f'.without({which})', replace(plan, entries=entries)

    # Goes on from any past that was asked about before, so they share what Madi remembers
    def ask(self):
        i = self.r.randrange(len(self.asked))
        text, plan = self.asked[i]

        for _ in range(self.r.choice((1, 1, 1, 2))):
            self.current = i
            try:
                more = self.one(plan)
                if more is None:
                    return None
                if f'past_{len(self.asked)}.' in more[0]:
                    more = more[0].replace(f'past_{len(self.asked)}.', text + '.'), more[1]
                text, plan = text + more[0], more[1]
                outcome = Outcome(self.case, plan)
            except (MadiError, TooLong, RecursionError):
                return None

        self.asked.append((f'past_{len(self.asked)}', plan))
        names = [] if outcome.error else outcome.names()
        return text, outcome.text(names), names
