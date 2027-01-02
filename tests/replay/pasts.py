"""Works out what happened in a past, always from the start"""
import math
from dataclasses import dataclass, replace

from world import *


@dataclass(frozen=True)
class Entry:
    """A step in a past, with what was done to it"""
    step: Step
    is_added: bool = False
    is_skipped: bool = False


@dataclass(frozen=True)
class Plan:
    """What a past is made of. Everything about it is in here"""
    code: Code
    entries: tuple
    stop: int
    until: object = None
    is_before: bool = False
    has_end: bool = False
    suppose: object = None

    # How many requests get that, since a past inside of such a reply does not have it
    replies: object = None
    is_fixed: bool = False
    trying: int = 0         # A refused step to do anyway
    edits: tuple = ()       # Pairs of the number of a step and a function that takes the code and gives another

    def __hash__(self):
        return id(self)


# What happened in a past, worked out from the start
class Outcome:
    def __init__(self, case, plan, budget=None):
        self.case, self.plan, self.budget = case, plan, budget or [MAX_STEPS]
        self.is_inside = budget is not None
        self.error, self.gap, self.where, self.missed, self.session = None, None, 'the start', [], None
        self.web = Saved([e.step for e in plan.entries]) if case.has_web else None
        self.answered, self.i, self.part, self.now = 0, 0, 'step', {}
        self.is_giving = False
        recorded = case.program

        try:
            s = self.session = Session(case.seed, plan.entries[0].step.time, plan.code, self.web, self.budget, case.draws, self.past)
            self.answer()

            for i in range(1, plan.stop + 1):
                entry = plan.entries[i]
                step = entry.step

                self.begin(i, 'timers')
                s.wait(step.time)
                self.edit(i)
                self.answer()

                self.begin(i, 'step')
                try:
                    now = s.carry(step, recorded)
                except MadiError:
                    if not entry.is_skipped:
                        raise
                    now = step
                if step.kind == 'code':
                    recorded = step.what

                self.now[i] = step = now or step
                is_gone = now is not None and not s.knows(step)

                if is_gone:
                    self.missed.append(i)
                is_done = not (is_gone or now is None or entry.is_skipped or step.kind == 'code' and self.is_fixed(i))

                # What was refused may be fine with this code
                if is_done and step.refused and plan.trying != i and self.is_refused(i):
                    is_done = False
                if not is_done:
                    s.skip(step, not entry.is_added)
                else:
                    s.step(step, self.number_of(i) if entry.is_added else None)
                self.answer()

            if plan.until is not None or any(n > plan.stop for n, _, _ in plan.edits):
                self.begin(plan.stop + 1, 'timers')
                if plan.until is not None:
                    s.wait(plan.until, plan.is_before)
                self.edit(plan.stop + 1)
                if plan.has_end or any(n > plan.stop for n, _, _ in plan.edits):
                    s.draw()
                self.answer()
        except MadiError as e:
            self.error = e.message
        except StopIteration:
            pass

    def is_refused(self, i):
        plan = replace(self.plan, stop=i, until=None, is_before=False, has_end=False, trying=i, edits=tuple(e for e in self.plan.edits if e[0] <= i))
        trial = Outcome(self.case, plan, self.budget if self.is_inside else None)
        return not trial.error and any(step == i and how == 'step' for _, step, how in trial.session.broken)

    # A place in words
    def place(self, i, part):
        if i > self.plan.stop:
            return 'the change at the end' if part == 'change' else 'the end'
        if i == 0:
            return 'the start'

        step = self.plan.entries[i].step
        kind = {'run': 'line', 'block': 'line', 'code': 'code change'}.get(step.kind, step.kind)
        name = '' if step.kind == 'code' else f": '{step.name}'"
        return ('' if part == 'step' else f'the {part} before ') + f'{kind} {i} of {len(self.plan.entries) - 1}{name}'

    def begin(self, i, part):
        self.i, self.part, self.where = i, part, self.place(i, part)

        if not self.is_inside:
            self.budget[0] = MAX_STEPS

    # Requests that have no saved reply. Without an answer nobody knows how it goes on
    def answer(self):
        while self.web and self.answered < len(self.web.missing) and self.answered != self.plan.replies:
            address = self.web.missing[self.answered]
            self.answered += 1

            if self.plan.suppose is None:
                self.gap = address
                raise StopIteration

            self.is_giving = True
            self.session.suppose(-self.answered, self.plan.suppose)
            self.is_giving = False

    # The program can ask about its own past here too, which has the same changes
    def past(self, session, change):
        count = session.history - 1
        plan = replace(self.plan, entries=self.plan.entries[:count + 1], stop=count, until=session.time, is_before=session.is_ticking,
            has_end=False, trying=0, edits=tuple(e for e in self.plan.edits if e[0] <= count),
            replies=self.answered - 1 if self.is_giving else self.plan.replies)
        return Outcome(self.case, self.case.changed(plan, change, session.budget), session.budget)

    def is_fixed(self, step):
        return self.plan.is_fixed or any(n <= step and fixes for n, _, fixes in self.plan.edits)

    def edit(self, step):
        for n, change, _ in self.plan.edits:
            if n == step:
                self.where = self.place(step, 'change')
                self.session.change(change(self.session.code), 'change')

    def steps_now(self):
        steps = [e.step for e in self.plan.entries]

        if self.plan.is_fixed or any(fixes for _, _, fixes in self.plan.edits):
            steps = [self.now.get(i, s) for i, s in enumerate(steps)]

        return steps

    def problem(self):
        if self.error:
            return f'{FILE} stopped at {self.where}: {self.error}'

        # What isn't answered only matters for what comes later
        if self.gap and self.i <= self.plan.stop and (self.i < self.plan.stop or self.part == 'timers' or self.plan.until is not None):
            return f'After {self.where} nobody knows, since it asks for GET {self.gap}, and there is no saved reply for that'

    # Where the random numbers of an added step start
    def number_of(self, i):
        time = self.plan.entries[i].step.time
        before = sum(e.is_added and e.step.time == time for e in self.plan.entries[:i])
        return math.floor(time * 1000) % 900000 + before * 1000000

    def text(self, names):
        out = self.problem()

        if out:
            out += '\n'
        else:
            values = self.session.scope.names
            out = ''.join(self.session.said)
            out += 'names ' + ' '.join(sorted([*values, *START_NAMES])) + '\n'
            out += ''.join(f'{n} = {model.text(values[n])}\n' for n in names)
            out += 'kept ' + ' '.join(sorted(self.session.kept)) + '\n'

        broken = [f'{n}, at {self.place(i, how)}' for n, i, how in (self.session.broken if self.session else [])]
        late = self.session.pending() if self.session else []

        if self.plan.has_end and not self.problem():
            broken += [f'did not happen: {n}' for n in late]

        out += 'broken ' + ' | '.join(broken) + '\nlate ' + ' | '.join(late) + '\n'
        out += 'steps ' + ' | '.join(s.name for s in self.steps_now()[1:self.plan.stop + 1]) + '\n'
        return out + f'missed {" ".join(map(str, self.missed))}\n'

    def names(self):
        return sorted(n for n, v in self.session.scope.names.items()
            if n not in START_NAMES and not isinstance(v, (Function, Thing)) and is_plain(v))


# What madi replay prints with other code, and where it stops if that code doesn't know a click or needs another reply
def replay_other(case, program):
    steps, budget = case.steps, [MAX_STEPS]
    web = Saved(steps, True) if case.has_web else None
    s, recorded, done, before = None, case.program, [], []

    # The program sees the steps as they are now
    def past(session, change):
        plan = Plan(Code(program), tuple(done[:session.history]), session.history - 1, session.time, session.is_ticking)
        return Outcome(case, case.changed(plan, change, session.budget), session.budget)

    everything = Plan(Code(program), tuple(Entry(s) for s in steps if s.kind != 'end'), 0, is_fixed=True)

    for i, step in enumerate(steps):
        budget[0] = MAX_STEPS
        kind = {'run': 'line', 'code': 'code change'}.get(step.kind, step.kind)
        count = sum(s.kind not in ('start', 'end') for s in steps)
        name = '' if step.kind == 'code' else f": '{step.name}'"
        where = f'the {step.kind}' if step.kind in ('start', 'end') else f'{kind} {i} of {count}{name}'
        problem = None

        try:
            if not s:
                s = Session.__new__(Session)
                s.__init__(case.seed, step.time, Code(program), web, budget, case.draws, past)
                done.append(Entry(step))
            else:
                s.asks = []
                s.wait(step.time)
                now = s.carry(step, recorded)
                before, s.asks = s.asks, []
                if now and not s.knows(now):
                    problem = 'nothing listens'
                elif now is None or step.kind == 'code' or step.refused and Outcome(case, everything).is_refused(i):
                    done.append(Entry(step, is_skipped=True))
                    s.skip(step, True)
                else:
                    done.append(Entry(replace(now, made_with=program)))
                    s.step(now)

            # What this program asked for, which can be something else than when it was recorded
            if not problem:
                done[-1] = replace(done[-1], step=replace(done[-1].step, asks=tuple(before + s.asks)))
        except MadiError:
            problem = 'an error'

        if step.kind == 'code':
            recorded = step.what
        if problem or web and web.missing:
            return ''.join(s.said) + f'\nReplay stopped at {where}\n'

    return ''.join(s.said) + '\nthe end\n'


def is_plain(v):
    return all(map(is_plain, v)) if isinstance(v, list) else not isinstance(v, (Function, Thing))


# Without what a change does to those names from a later step on, since something else says what they are until the end
def without_change(plan, since, gone):
    def without(e):
        number, change, fixes = e

        def change_others(code):
            after = change(code)
            kept = lambda old, new: tuple(v for v in new if v[0] not in gone) + (() if fixes else tuple(v for v in old if v[0] in gone))
            return Code(after.program, kept(code.values, after.values), kept(code.actions, after.actions))

        return (number, change_others, fixes) if number > since else e

    return tuple(without(e) for e in plan.edits)
