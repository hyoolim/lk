#!/usr/bin/env python3
"""Checks that a recording that madi shorten made still shows the same mistake.

Makes random recordings, longer than those of replay.py, and shortens each where something goes wrong. What's left has to
replay the same, break the same rule or have the same error, and not have more steps. Shortening it again has to work too.
If nothing goes wrong, it has to say so.

Usage: shorten.py path/to/madi path/to/stdlib [seed] [count]
"""
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

from replay import DRIVER, quote, recording_text
from sessions import *

STEP = re.compile(r'^(?:click|do|enter|run|code|reply) ', re.M)


def check(madi, lib, seed, folder):
    case = Case(seed, can_be_old=False, most=30)
    folder = f'{folder}/{seed}'
    os.makedirs(folder)
    run = lambda *args: subprocess.run([madi, '-l', lib, *args], cwd=folder, capture_output=True, text=True, timeout=600)

    # The model writes other errors than Madi, so Madi does the recording
    with open(f'{folder}/record.madi', 'w') as file:
        file.write(DRIVER + f"write(live({quote(recording_text(case, False))}, _retrieve('plain')))\n")

    text = run('record.madi').stdout
    problem = lambda what: (f'FAILED: recording {seed}: {what}\n{text}', 0, 0, 0)

    with open(f'{folder}/long.gibo', 'w') as file:
        file.write(text)

    replayed = run('replay', 'long.gibo')

    if replayed.returncode != 0:
        return problem(f'cannot be replayed: {replayed.stderr}')

    wrong = 'Broken rule: ' in replayed.stderr or '\nrefused ' in text or bool(case.error)
    made = run('shorten', 'long.gibo')

    if not wrong:
        return (None, 0, 0, 0) if made.returncode == 1 and made.stderr.startswith('Nothing goes wrong') else problem(f'finds a mistake: {made.stdout}{made.stderr}')
    if made.returncode == 1 and 'is broken at the start already' in made.stderr:
        ok = 'first at the start' in replayed.stderr and '\nrefused ' not in text and not case.error
        return (None, 0, 0, 0) if ok else problem(made.stderr)
    if made.returncode != 0:
        return problem(f'exit status {made.returncode}: {made.stdout}{made.stderr}')

    before = len(STEP.findall(text))

    if not os.path.exists(f'{folder}/long-short.gibo'):
        return (None, 1, before, before) if 'It needs all of its steps' in made.stderr else problem(f'saves nothing: {made.stdout}{made.stderr}')

    saved = open(f'{folder}/long-short.gibo').read()
    left = len(STEP.findall(saved))
    replayed = run('replay', 'long-short.gibo')
    kind, what = re.match(r'(Broken rule|Error): ((?:.*\n)+?)(?:    |  madi)', made.stdout).groups()
    what = what.strip()

    if replayed.returncode != 0 or 'the same as recorded' not in replayed.stderr:
        return problem(f'replays differently: {replayed.stderr}\n{saved}')
    if kind == 'Error' and ('\n! ' not in saved or what.split('\n')[0] not in saved):
        return problem(f'has no error now: {what}\n{saved}')
    if kind == 'Broken rule' and f'Broken rule: {what}' not in replayed.stderr and not re.search(rf'^refused .*{re.escape(what)}', saved, re.M):
        return problem(f'breaks no rule now: {what}\n{saved}')
    if left >= before:
        return problem(f'is not shorter: {made.stdout}\n{saved}')

    again = run('shorten', 'long-short.gibo')

    if again.returncode != 0 or not again.stdout.startswith(f'{kind}: {what}'):
        return problem(f'cannot be shortened again: {again.stdout}{again.stderr}\n{saved}')

    return None, 1, before, left


def main():
    madi, lib = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    count = int(sys.argv[4]) if len(sys.argv) > 4 else 40
    sys.setrecursionlimit(10000)

    with tempfile.TemporaryDirectory() as folder, ThreadPoolExecutor(os.cpu_count()) as pool:
        results = list(pool.map(lambda i: check(madi, lib, seed * 1000000 + i, folder), range(count)))

    failed = [r[0] for r in results if r[0]]

    for problem in failed[:3]:
        print(problem)

    if failed:
        print(f'{len(failed)} of {count} recordings failed')
        sys.exit(1)

    shorter, before, left = (sum(r[i] for r in results) for i in (1, 2, 3))
    print(f'Shorten: {shorter} of {count} recordings with seed {seed} go wrong, and {left} of their {before} steps are left')


if __name__ == '__main__':
    main()
