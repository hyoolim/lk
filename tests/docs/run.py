"""Runs the examples in the documentation and in the skill, so that changes to Link don't leave them behind.

Usage: run.py path/to/lk path/to/stdlib page.md...

- A block of Link shows the value of a line after # =>, and its error after # Error:. examples.lk runs these
- One with a name, as in ```madi shop.madi, is a whole program, and a ```console block after it has commands and what
  they print
"""

import os
import re
import subprocess
import sys
import tempfile

FENCE = re.compile(r'^```(\S*) ?(\S*)\n(.*?)^```$', re.M | re.S)


def run_programs(lk, stdlib, page, text):
    """Returns the commands that printed something else"""
    failed = []

    with tempfile.TemporaryDirectory() as folder:
        # So that the commands work like installed ones. Both names are the same program
        commands = os.path.join(folder, 'bin')
        os.mkdir(commands)

        for name in 'madi', 'lk':
            with open(os.path.join(commands, name), 'w') as file:
                file.write(f'#!/bin/sh\nexec "{lk}" -l "{stdlib}" "$@"\n')

            os.chmod(os.path.join(commands, name), 0o755)

        env = dict(os.environ, PATH=commands + os.pathsep + os.environ['PATH'])

        for kind, name, code in FENCE.findall(text):
            if kind in ('link', 'madi') and name:
                with open(os.path.join(folder, name), 'w') as file:
                    file.write(code)

            elif kind == 'console':
                for part in re.split(r'^\$ ', code, flags=re.M)[1:]:
                    line, _, expected = part.partition('\n')
                    done = subprocess.run(['sh', '-c', line + ' 2>/dev/null' * ('2>' not in line)], cwd=folder, env=env,
                                          stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120)

                    if done.stdout != expected:
                        failed.append(f'{page}: $ {line}\n--- printed\n{done.stdout}{done.stderr}--- and not\n{expected}')

    return failed


def main():
    lk, stdlib, *pages = [os.path.abspath(path) for path in sys.argv[1:]]
    here = os.path.dirname(os.path.abspath(__file__))
    failed = []

    # The examples write files, and the pages can run next to each other
    with tempfile.TemporaryDirectory() as folder:
        running = [(page, subprocess.Popen([lk, '-l', stdlib, os.path.join(here, 'examples.lk'), page], cwd=folder,
                                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True))
                   for page in pages]

        for page, process in running:
            printed, _ = process.communicate(timeout=280)

            if process.returncode != 0:
                failed.append(printed)

    for page in pages:
        with open(page) as file:
            failed += run_programs(lk, stdlib, page, file.read())

    if failed:
        sys.exit('\n'.join(failed))

    print(f'The examples in {len(pages)} pages are right')


main()
