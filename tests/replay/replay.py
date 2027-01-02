#!/usr/bin/env python3
"""Checks that a replay shows what really would have happened.

Makes random programs and random sessions, and works out what should happen with a small model that's written here. It
always starts from the beginning and does one step after the other, without looking at how Madi does it. Then it asks
Madi in many ways: recording it live, replaying the recording, and going back in it, with other code, without a step,
with one more and so on, in any order. So a shortcut in Madi, such as starting from a saved state, gets caught if it
changes anything.

What programs do inside a step comes from tests/model/model.py.

Usage: replay.py path/to/madi path/to/stdlib [seed] [count]
"""
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor

from sessions import *

# Seconds until one run of Madi counts as stuck. A slow computer that does other tests too can need over 100
LIMIT = 1200


# What's in a new recording that was made from a gibo 1, where break was an error and everyone could use _id
def hide_breaks(code):
    code = re.sub(r'\{ \| n := 0; (.*?)\.do \{ n = \._id \}; n \}\(\)', r'\1._id', code)
    return re.sub(r'\b(loop|break)\b', r'_\1', code) if 'break' in code else code


def step_text(step, is_old=False, was_old=False):
    name = Writer2(True).code(step.what, 0) if is_old and step.kind == 'run' else step.name
    title = f'{step.kind} {step.time!r}{" " if name else ""}{name}\n'

    if step.kind == 'code':
        title += indent(step.what.old_text if is_old else hide_breaks(step.what.text) if was_old else step.what.text)
    if step.kind == 'reply':
        title += indent('\n' + step.what[1] + '\n')

    if step.refused:
        title += f'refused {step.refused}\n'

    return title + ''.join(f'ask {number} GET {address}\n' for number, address in step.asks)


def indent(text):
    return ''.join(f'    {line}\n' for line in text[:-1].split('\n'))


def output_text(printed, error):
    lines = printed.split('\n')
    rest = lines.pop()
    return ''.join(f'> {line}\n' for line in lines) + (f'| {rest}\n' if rest else '') + (f'! {error}\n' if error else '')


def recording_text(case, with_output=True, is_old=False, was_old=False):
    web = 'web https://x.com\n' if case.has_web else ''
    code = case.program.old_text if is_old else hide_breaks(case.program.text) if was_old else case.program.text
    text = f'gibo {1 if is_old else 20}\nprogram {FILE}\nseed {case.seed}\n{web}code\n' + indent(code)

    for step, output in zip(case.steps, case.outputs):
        text += step_text(step, is_old, was_old) + (output_text(*output) if with_output else '')

    return text


# Asks Madi. Each case prints what it finds, and the model says what that should be
DRIVER = '''
Mirror.look_inside
plain := { host | host.none }
drawing := { host | host.after { host.print('# ' ++ host.get('x1').toString ++ Newline) }; host.none }
number_from := VirtualMachine._retrieve('number from')
count_from_1 := { | f := VirtualMachine._retrieve('number from'); f(0); Nil }
code_of := { v |
    v.is?(List) ? { '[' ++ v.map { i | code_of(i) }.join(', ') ++ ']' } ! { v.toCode }
}

# Does the steps like madi record, and gives the same text
live := { text, language : Function | live(text, language, False) }

# With undoes?, every step is done, put back and done again, unless something in the session waits for later
moment := VirtualMachine._retrieve('new moment')
keep := VirtualMachine._retrieve('keep')
put_back := VirtualMachine._retrieve('put back')
live += { text, language : Function, undoes? | live(text, language, undoes?, False) }

# With saves?, the session is saved as text after every step, and another one goes on from that. A few can't be
last_minutes := Nil
cut := -1
unsaved := ['Cannot save while something waits', 'Cannot save a type that was made after the start: the type ']
live += { text, language : Function, undoes?, saves? |
    first_moment := moment()
    r := Replay.parse(text)
    printed := []
    out := { t | printed.push!(t); Nil }
    session := Nil
    result := [Replay.header(r.program, r.code, r.seed, r.access, r.loose)]
    count := 0
    asks := []
    web := type {
        access : Object? = r.access
        send := { request | count += 1; asks.push!(Replay.request(count, request)); count }
    } { }
    count_from_1()
    stopped := False
    r.steps.each { s |
        stopped ? Nil ! {
            printed.clear!
            asks.clear!
            s.asks.clear!
            result.push!(Replay.step_text(s))
            requests := count
            number := number_from(0)
            number_from(number)
            kept := undoes? && !session.nil? && (s.kind != 'code') ? { keep(session, first_moment) } ! Nil
            do_step := { | Replay.attempt { |
                s.kind == 'start' ? { session = Replay.start(r.seed, s.time, r.code, _retrieve('out'), language, r.access.nil? ? Nil ! { web }, Nil, r.loose, saves?) } ! {
                    s.refused.nil?.not? ? { session.skip!(s) } ! { s.kind == 'click' ? { session.click!(s.name, s.time) } ! {
                        s.kind == 'code' ? {
                            problem := session.problem_with(s.block)
                            problem.nil? ? Nil ! { raise('problem ' ++ problem) }
                            session.change!(s.block, s.time)
                        } ! { session.step!(s) }
                    } }
                }
            } }
            error := do_step()
            if(!kept.nil?) {
                put_back(kept)
                printed.clear!
                asks.clear!
                s.asks.clear!
                count = requests
                number_from(number)
                error = do_step()
            }
            result.push!(asks.join ++ Replay.output(printed.join, error))
            error.nil? ? Nil ! { stopped = True }
            saves? && error.nil? ? {
                number = number_from(0)
                number_from(number)
                state := Nil
                problem := Replay.attempt { state = session.save_state }
                problem.nil? ? {
                    if(result.size > cut && (s.kind != 'end')) {
                        cut = 1000000
                        cut_at := result.size
                        begin := Replay.last_header(r.program, r.code, r.seed, r.access, 5, state, r) ++ Replay.title('start', '', session.time)
                        last_minutes = { | begin ++ result.offset(cut_at).join }
                    }
                    session = Replay.resume(state, _retrieve('out'), language, r.access.nil? ? Nil ! { web })
                } ! { if(!unsaved.any? { u | problem.startsWith(u) }) { raise(problem) } }
            }
        }
    }
    result.join
}

# What madi record --last has at the end, if it began to keep the last minutes at one of the steps. That has to replay the
# same, and its past ends like the one of the whole recording
check_last := { text, language : Function, names, at |
    cut = at
    last_minutes = Nil
    live(text, language, False, True)

    # Some always wait for something, which can't be saved
    if(last_minutes.nil?) { writeLine('the same'); return(Nil) }
    text = last_minutes()
    r := Replay.parse(text)
    count_from_1()
    found := Replay.again(r, r.program, r.code, { t | Nil }, { s | }, language)
    p := Replay.past(text, language)
    whole := Replay.past(text_of_all, language)
    different := names.reject { n | code_of(p.get(n)) == code_of(whole.get(n)) }
    writeLine(found ||| 'the same', different.size == 0 ? '' ! { ', but different: ' ++ different.join(' ') })
}
text_of_all := ''

# What it prints with other code
other := { text, code, language : Function |
    r := Replay.parse(text)
    printed := []
    count_from_1()
    result := Replay.again(r, r.program, code, { t | printed.push!(t); Nil }, { s | }, language)
    write(printed.join)
    writeLine(Newline, result.nil? ? 'the end' ! { result.split(Newline).at(0) })
}

# What it says about a recording that has all of that
again := { text, language : Function |
    r := Replay.parse(text)
    count_from_1()
    result := Replay.again(r, r.program, r.code, { t | Nil }, { s | }, language)
    result.nil? ? 'the same' ! result
}

# A session can stop after any step and go on later, like the playground does. Two of them at a time shouldn't
# matter to each other, and neither should how values are shown. This takes long, so only some of them do it
frame_text := { f |
    f.id ++ ' ' ++ f.printed ++ f.values.keys.sort.map { n | v := f.values.at(n); n ++ ' = ' ++ v.text ++ ' ' ++ (v.items ||| '') }.join(', ')
}
trace_text := { t | t.frames.map { f | frame_text(f) }.join(Newline) ++ (t.problem ||| '') ++ t.done.missed.join(' ') ++ t.done.printed }
check_pieces := { p, names |
    source := Past.parts_of(p).at(0)
    plan := Past.parts_of(p).at(1)
    whole := trace_text(Past.trace(source, plan))
    one := Past.start_trace(source, plan, True)
    two := Past.start_trace(source, plan, True)
    0.to(plan.stop + 1).each { i | one.go!(i); i % 3 == 1 ? { two.go!(i) } }
    two.go!(plan.stop + 1)
    trace_text(one) == whole && (trace_text(two) == whole) ? Nil ! { writeLine('different in pieces') }
    p.problem.nil? ? { names.each { n | v := [p.get(n)]; Past.show(v.at(0)) == Past.show_slowly(v.at(0), 0) ? Nil ! { writeLine('shown differently: ', n) } } }
}
shown := 0
show := { p, names |
    shown += 1
    shown % 6 == 1 ? { check_pieces(p, names) }
    problem := p.problem
    problem.nil?.not? ? { writeLine(problem) } ! {
        write(p.printed)
        writeLine('names ', p.names.join(' '))
        names.each { n | writeLine(n, ' = ', code_of(p.get(n))) }
        writeLine('kept ', p.kept.sort.join(' '))
    }
    writeLine('broken ', p.broken.map { b | b.toString }.join(' | '))
    writeLine('late ', p.pending.join(' | '))
    writeLine('steps ', p.steps.map { s | s.name }.join(' | '))
    writeLine('missed ', p.missed.join(' '))
}
# Everything that madi show asks for, without saved states, while it saves them, and with what's there then
answers := { past, names |
    found := []
    ask := { block |
        text := Nil
        problem := Replay.attempt { text = block().toString }
        found.push!(problem ||| text)
    }
    look := { |
        0.to(past.size).each { i | ask { | past.inside(i) } }
        [*names, 'nothing_like_it'].each { n | ask { | past.follow(n).map { m | [m.step, m.timers?, m.value, m.amount, m.changed?].join(' ') } .join(Newline) } }
    }
    ask { | past.broken.map { b | b.toString } .join(Newline) }
    ask { | past.problem }
    ask { | past.printed }
    ask { | past.names.join(' ') ++ ' ' ++ past.missed.join(' ') }
    names.each { n | ask { | Past.show(past.get(n)) } }
    [*names, 'nothing_like_it'].each { n | ask { | past.last_value(n) } }
    1.to(past.size).each { i | if(!Past.parts_of(past).at(0).steps.at(i).refused.nil?) { ask { | Past.refuses?(past, i) } } }
    look()
    found
}
check_states := { recording, language, names, other |
    make := { states? | past := Replay.past(recording, @language); states? ? { Past.keep_states(past, recording) } ! past }
    half := { p | (p.size + 1) // 2 }
    made_up := { p | p.suppose(['* 200 milk']) }

    # Each of these takes long, so a program gets one of the others
    others := [
        { p | p.from(half(p)).with_code(other) }, { p | made_up(p.with_code(other)) }
        { p | made_up(p.from(half(p)).with_code(other)).suppose_similar }, { p | p.without(half(p)) }, { p | p.from(half(p)).add(p.steps.last) }
    ]
    [{ p | p }, { p | p.with_code(other) }, others.at(recording.size % others.size)].keep { change | Replay.attempt { change(make(False)) } .nil? } .each { i, change |
        plain := answers(change(make(False)), names)
        ['while saving', 'with states'].each { when |
            kept := answers(change(make(True)), names)
            if(kept != plain) {
                n := 0.to(plain.size - 1).find { n | plain.at(n) != kept.at(n) }
                a := plain.at(n).split(Newline) ++ ['']
                b := kept.at(n).split(Newline) ++ ['']
                l := 0.to(a.size.min(b.size) - 1).find { l | a.at(l) != b.at(l) } ||| 0
                return("{when}, code {i}, question {n}, line {l}: {a.at(l).toCode} and not {b.at(l).toCode}")
            }
        }
    }
    'the same'
}
'''


def driver_of(cases):
    text = DRIVER

    for i, case in enumerate(cases):
        plain = recording_text(case, False, case.is_old)
        language = f"_retrieve('{'drawing' if case.draws else 'plain'}')"
        text += f"part{i} := {{ |\nrecording := {quote(plain)}\ntold := live(recording, {language})\nwriteLine('=== live')\nwrite(told)\n"
        text += f"writeLine('=== undone')\nwrite(live(recording, {language}, True))\n"

        # There's no past before a saved state
        if not re.search(r'\bpast\b', plain):
            text += f"writeLine('=== saved')\nwrite(live(recording, {language}, False, True))\n"
            if not case.error:
                cut = case.seed % (2 * len(case.steps))
                text += f"writeLine('=== last')\ntext_of_all = recording\ncheck_last(recording, {language}, {names_text(case.names)}, {cut})\n"
        text += "writeLine('=== again')\nwriteLine(again(told, " + language + "))\npast := Replay.past(recording, " + language + ")\n"
        text += f"writeLine('=== 0')\nshow(past, {names_text(case.names)})\n"

        for n, (code, _, names) in enumerate(case.questions):
            text += f"past_{n + 1} := {code}\n"
        if case.is_old and not case.error:
            text += f"writeLine('=== old')\nwriteLine(again({quote(recording_text(case, True, True))}, {language}))\n"
        if case.other:
            text += f"writeLine('=== other')\nother(recording, {quote(case.other.text)}, {language})\n"
        for n in case.order:
            code, _, names = case.questions[n]
            text += f"writeLine('=== {n + 1}')\nshow(past_{n + 1}, {names_text(names)})\n"

        # madi show keeps saved states for the next time. That's slow with one after every step
        if case.keeps_states:
            text += f"writeLine('=== states')\nwriteLine(check_states(recording, {language}, {names_text(case.names)}, {quote(case.other.text if case.other else case.program.text)}))\n"

        # Asking changes nothing about the first one
        text += f"writeLine('=== end')\nshow(past, {names_text(case.names)})\n"
        text += f"}}\nwriteLine('====== {i}')\nfailed{i} := Replay.attempt {{ part{i}() }}\n"
        text += f"failed{i}.nil? ? Nil ! {{ writeLine('=== failed'); writeLine(failed{i}) }}\n"

    return text


def names_text(names):
    return '[' + ', '.join(quote(n) for n in names) + ']'


# The words in the errors of Madi may change, and so can the lines
def simplify(text):
    lines = []

    for line in text.split('\n'):
        is_error = line.startswith('! ')
        head, message = '! ' if is_error else '', line[2:]

        if line.startswith(FILE + ' stopped at '):
            # The name of a step can have a colon in it too
            for end in ("': ", ' the end: ', ' the start: ', 'the change at the end: '):
                if end in line:
                    head, message = line.split(end, 1)
                    head += end
                    is_error = True
                    break
            else:
                head, message = line.split(': ', 1)
                head, is_error = head + ': ', True
        if is_error:
            message = message.split(' (line ')[0]
            line = head + (message if message in OURS else OTHER)
        lines.append(line)

    return '\n'.join(lines)


OURS = ['below'] + [f'e{i}' for i in range(9)]


def make(seed, questions=12):
    case = Case(seed)
    asker = Asker(case)
    first = Outcome(case, asker.first)
    case.names = [] if first.error else first.names()
    case.first = first.text(case.names)
    case.questions = []
    case.other = case.maker.edited(case.program)

    try:
        case.other_said = replay_other(case, case.other)
    except (TooLong, RecursionError):
        case.other = None

    if case.other and case.other.text == case.program.text:
        case.other = None

    for _ in range(questions):
        q = asker.ask()
        if q:
            case.questions.append(q)

    case.keeps_states = seed % 10 == 0
    case.order = list(range(len(case.questions)))
    case.r.shuffle(case.order)
    return case


def expected(case):
    live = recording_text(case, was_old=case.is_old)

    # In older ones a name with ? could have any value, so they don't become new ones
    if case.is_old:
        live = live.replace(f'\nseed {case.seed}\n', f'\nseed {case.seed}\nloose names characters methods functions\n', 1)

    result = {'live': live, 'undone': live, 'again': 'the same\n', '0': case.first, 'end': case.first}
    if case.keeps_states:
        result['states'] = 'the same\n'
    if not re.search(r'\bpast\b', recording_text(case)):
        result['saved'] = live
        if not case.error:
            result['last'] = 'the same\n'
    if case.is_old and not case.error:
        result['old'] = 'the same\n'
    if case.other:
        result['other'] = case.other_said
    result.update({str(i + 1): q[1] for i, q in enumerate(case.questions)})
    return result


def run(madi, lib, cases, folder, name):
    path = os.path.join(folder, name + '.madi')

    with open(path, 'w') as f:
        f.write(driver_of(cases))

    # Saves states after every step
    env = {**os.environ, 'MADI_STATES': '0', 'XDG_CACHE_HOME': os.path.join(folder, name + '-states')}
    result = subprocess.run([madi, '-l', lib, path], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=LIMIT, env=env)
    parts = result.stdout.decode('latin1').split('====== ')[1:]
    got = {}

    for part in parts:
        number, rest = part.split('\n', 1)
        got[int(number)] = {p.split('\n', 1)[0]: p.split('\n', 1)[1] for p in rest.split('=== ')[1:]}

    return got, result


# The real commands, with the real time
def check_commands(madi, lib, case, folder):
    folder = tempfile.mkdtemp(dir=folder)
    clicks = ''.join(s.name + '\n' for s in case.steps if s.kind in ('click', 'do'))

    with open(os.path.join(folder, FILE), 'w') as f:
        f.write(case.program.text)

    def command(*args):
        return subprocess.run([madi, '-l', lib, *args], input=clicks.encode(), stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=LIMIT, cwd=folder)

    recorded = command('record', FILE)
    replayed = command('replay', FILE.replace('.madi', '.gibo'))
    problem = replayed.stderr.decode('latin1')[-600:] if replayed.returncode else ''
    return recorded.stdout.decode('latin1') + 'exit 0\n', replayed.stdout.decode('latin1') + problem + f'exit {replayed.returncode}\n'


def check(madi, lib, seeds, folder):
    cases = [make(s) for s in seeds]
    got, result = run(madi, lib, cases, folder, str(seeds[0]))
    problems = []

    for i, case in enumerate(cases):
        mine = got.get(i, {})

        for name, should in expected(case).items():
            did = mine.get(name, '(did not run) ' + mine.get('failed', result.stderr.decode('latin1')[-600:]))

            if simplify(did) != simplify(should):
                problems.append((seeds[i], case, name, should, did))
                break
    for seed, case in list(zip(seeds, cases))[:3]:
        recorded, replayed = ('', '') if case.has_web else check_commands(madi, lib, case, folder)

        if recorded != replayed:
            problems.append((seed, case, 'commands', recorded, replayed))

    return problems, sum(len(c.questions) for c in cases)


WHAT = {
    'live': 'doing it live',
    'undone': 'doing every step, putting it back and doing it again',
    'saved': 'saving it after every step and going on from that',
    'again': 'replaying it',
    'old': 'replaying it as a gibo 1',
    'other': 'replaying it with the code at the end',
    'commands': 'madi record and madi replay',
    '0': 'its past',
    'end': 'its past, asked again',
    'states': 'asking what madi show does, with saved states',
    'last': 'replaying only its last steps',
}


# Runs in a process of its own, which can't send back what has functions in it
def check_group(work):
    sys.setrecursionlimit(10000)
    problems, asked = check(*work)
    return [(p[0], describe(p)) for p in problems], asked


def describe(problem):
    seed, case, name, should, did = problem
    a, b = should.split('\n') + [''], did.split('\n') + ['']
    same = lambda x, y: simplify(x) == simplify(y)
    line = next((n for n, (x, y) in enumerate(zip(a, b)) if not same(x, y)), min(len(a), len(b)) - 1)
    what = WHAT.get(name)

    # A past can come from another one
    if not what:
        what = case.questions[int(name) - 1][0]
        while what.startswith('past_'):
            number, rest = what[5:].split('.', 1)
            what = case.questions[int(number) - 1][0] + '.' + rest
    return (f'FAILED: program {seed}\n    expected: {a[line]}\n    but got:  {b[line]}\n    on line {line + 1} of {what}\n'
        + recording_text(case) + (case.other.text if name == 'other' else ''))


def main():
    madi, lib = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    count = int(sys.argv[4]) if len(sys.argv) > 4 else 200
    sys.setrecursionlimit(10000)
    seeds = [seed * 1000000 + i for i in range(count)] if seed < 1000000 else [seed + i for i in range(count)]
    groups = [seeds[i:i + 5] for i in range(0, count, 5)]
    failed, asked = [], 0

    with tempfile.TemporaryDirectory() as temporary:
        folder = os.environ.get('REPLAY_OUT') or temporary

        with ProcessPoolExecutor(os.cpu_count()) as pool:
            for problems, questions in pool.map(check_group, [(madi, lib, g, folder) for g in groups]):
                failed += problems
                asked += questions

    for problem in failed[:3]:
        print(problem[1])

    if failed:
        print(f'{len(failed)} of {count} programs failed: {[p[0] for p in failed][:40]}')
        sys.exit(1)

    print(f'Replay: {count} programs with seed {seed} and {asked} other pasts of them were as they should be')


if __name__ == '__main__':
    main()
