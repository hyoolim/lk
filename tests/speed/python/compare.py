#!/usr/bin/env python3
# Times the same programs in Madi and in Python. Usage: compare.py path/to/madi path/to/stdlib [program...]
#
# It isn't one of the tests, since seconds depend on the computer and on what else it does. Each number is the
# best of a few runs, without the time that it takes to start.
import os
import subprocess
import sys
import time

RUNS = 5
HERE = os.path.dirname(os.path.abspath(__file__))


def get_seconds(command):
    start = time.perf_counter()
    done = subprocess.run(command, capture_output=True, text=True)

    if done.returncode != 0:
        sys.exit(f'{command} failed\n{done.stderr[-2000:]}')

    return time.perf_counter() - start, done.stdout


def measure(command, empty):
    runs = [get_seconds(command + [program]) for program in [empty] * RUNS]
    start = min(seconds for seconds, _ in runs)

    def get_best(program):
        runs = [get_seconds(command + [program]) for _ in range(RUNS)]
        return max(min(seconds for seconds, _ in runs) - start, 0.0001) * 1000, runs[0][1]

    return get_best


def main():
    madi, stdlib = (os.path.abspath(path) for path in sys.argv[1:3])
    names = sys.argv[3:] or sorted(name.removesuffix('.madi') for name in os.listdir(HERE) if name.endswith('.madi'))
    in_madi, in_python = measure([madi, '-l', stdlib], os.devnull), measure([sys.executable, '-I'], os.devnull)

    print(f'{"":10}{"Madi":>9}{"Python":>9}')

    for name in names:
        madi, printed = in_madi(os.path.join(HERE, name + '.madi'))
        python, expected = in_python(os.path.join(HERE, name + '.py'))

        if printed != expected:
            sys.exit(f'{name} printed {printed!r} in Madi and {expected!r} in Python')

        print(f'{name:10}{madi:6.0f} ms{python:6.0f} ms  {madi / python:5.1f} times as long')


if __name__ == '__main__':
    main()
