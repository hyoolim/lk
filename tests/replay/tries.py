#!/usr/bin/env python3
"""Checks that whatever madi try finds is really there.

Runs madi try on random programs. Each recording that it saves has to replay the same, and break what madi try says it
breaks. The same seed also has to find the same again.

Usage: tries.py path/to/madi path/to/stdlib [seed] [count]
"""
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

from sessions import *


def check(madi, lib, seed, folder):

    # Old ones have numbers around ||, and stop with an error before there's anything to try
    text = Case(seed, can_be_old=False).program.text
    outputs = []

    for name in ('a', 'b'):
        os.makedirs(f'{folder}/{seed}/{name}')

        with open(f'{folder}/{seed}/{name}/p.madi', 'w') as file:
            file.write(text)

        run = lambda *args: subprocess.run([madi, '-l', lib, *args], cwd=f'{folder}/{seed}/{name}', capture_output=True, text=True, timeout=600)
        tried = run('try', '--seed', str(seed), '--count', '15', 'p.madi')
        outputs.append(tried.stdout + tried.stderr)

    problem = lambda what: (f'FAILED: program {seed}: {what}\n{outputs[0]}\n{text}', 0)
    found = re.findall(r'^(Broken rule|Error): (.*(?:\n(?!    |  madi).*)*)\n(?:    .*\n)+  madi replay (.*)$', outputs[0], re.M)

    if outputs[0] != outputs[1]:
        return problem('the same seed found something else: ' + outputs[1])
    if len(found) != outputs[0].count('  madi replay ') or tried.returncode != (1 if found else 0) or 'with 15 tries' not in outputs[0]:
        return problem(f'exit status {tried.returncode}')

    for kind, what, file in found:
        replayed = run('replay', file)
        saved = open(f'{folder}/{seed}/b/{file}').read()

        if replayed.returncode != 0 or 'the same as recorded' not in replayed.stderr:
            return problem(f'{file} replays differently: {replayed.stderr}')
        if kind == 'Error' and f'! {what}' not in saved.replace('\n! ', '\n').replace('\n', '\n! ', 0) and '\n! ' not in saved:
            return problem(f'{file} has no error')
        if kind == 'Broken rule' and f'Broken rule: {what}' not in replayed.stderr:
            return problem(f'{file} breaks no rule')

    return None, len(found)


def main():
    madi, lib = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    count = int(sys.argv[4]) if len(sys.argv) > 4 else 40
    sys.setrecursionlimit(10000)

    with tempfile.TemporaryDirectory() as folder, ThreadPoolExecutor(os.cpu_count()) as pool:
        results = list(pool.map(lambda i: check(madi, lib, seed * 1000000 + i, folder), range(count)))

    failed = [problem for problem, _ in results if problem]

    for problem in failed[:3]:
        print(problem)

    if failed:
        print(f'{len(failed)} of {count} programs failed')
        sys.exit(1)

    print(f'Tries: {sum(n for _, n in results)} ways to break {count} programs with seed {seed} replayed the same')


if __name__ == '__main__':
    main()
