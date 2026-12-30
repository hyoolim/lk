#!/usr/bin/env python3
# Checks that Madi didn't get slower. Usage: speed.py path/to/madi path/to/stdlib path/to/playground [--update]
#
# It counts the instructions that the processor does, with valgrind. Seconds depend on the computer and
# on what else it does, but this gives the same number every time. So a program that needs more of them
# than expected.txt says needs them because of a change. Growing by a few percent is fine.
#
# If it's worth it, --update writes the new numbers. Do that after making something faster too, so
# that it stays that way. They're for gcc on Ubuntu, as in the workflow. Other compilers give others.
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile

ALLOWED = 1.10
HERE = os.path.dirname(os.path.abspath(__file__))
EXPECTED = os.path.join(HERE, 'expected.txt')
PROGRAMS = os.path.join(HERE, 'programs')


def count(madi, stdlib, program, folder):
    command = ['valgrind', '--tool=cachegrind', '--cache-sim=no', '--cachegrind-out-file=/dev/null',
               madi, '-l', stdlib, os.path.join(PROGRAMS, program + '.madi'), folder]
    done = subprocess.run(command, capture_output=True, text=True, cwd=folder, timeout=600)
    found = re.search(r'I\s+refs:\s+([\d,]+)', done.stderr)

    if done.returncode != 0 or found is None or re.search(r'^stopped\t', done.stdout, re.M):
        sys.exit(f'{program} failed\n{done.stdout[-2000:]}\n{done.stderr[-2000:]}')

    return int(found[1].replace(',', ''))


def read_expected():
    if not os.path.exists(EXPECTED):
        return {}

    with open(EXPECTED) as file:
        lines = [line.split() for line in file if not line.startswith('#')]

    return {name: float(millions) for name, millions in lines}


def main():
    madi, stdlib, playground = (os.path.abspath(path) for path in sys.argv[1:4])
    is_update = '--update' in sys.argv

    if shutil.which('valgrind') is None:
        sys.exit('This needs valgrind, which only works on Linux. GitHub runs it after every push')

    programs = sorted(name.removesuffix('.madi') for name in os.listdir(PROGRAMS) if name.endswith('.madi'))
    expected = read_expected()

    with tempfile.TemporaryDirectory() as folder:
        # The looks are made beforehand, like for the page
        app = os.path.join(folder, 'app')
        shutil.copytree(playground, app)
        subprocess.run([madi, '-l', stdlib, f'{app}/make-looks.madi', f'{app}/play-looks.madi', f'{app}/play-looks.css',
                        f'{app}/play-looks-made.madi'], check=True, stdout=subprocess.DEVNULL)

        with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
            counts = pool.map(lambda name: count(madi, stdlib, name, folder) / 1e6, programs)
            found = dict(zip(programs, counts))

    slower = []

    for name in programs:
        was = expected.get(name)
        change = '' if was is None else f'{(found[name] / was - 1) * 100:+.1f}%'
        print(f'{name:12} {found[name]:9.1f} million instructions  {change}')

        if was is None or found[name] > was * ALLOWED:
            slower.append(name)

    if is_update:
        with open(EXPECTED, 'w') as file:
            file.write('# Millions of instructions that each program takes, see speed.py\n')
            file.writelines(f'{name} {found[name]:.1f}\n' for name in programs)

    elif slower:
        sys.exit(f'Slower than expected: {", ".join(slower)}. If that is worth it, run make speed UPDATE=1 on Linux')


main()
