#!/usr/bin/env python3
"""Compares Gzip and Zip with the ones in Python, on random data.

Python has to read what Madi writes, and Madi what Python writes in all of the ways that zlib knows. Then the same with
some bytes changed, cut off or added: Madi has to raise an error, or read the same as before or as Python does. With the
asan preset this also finds mistakes with memory.

Usage: pack.py path/to/madi path/to/stdlib [seed] [count]
"""
import gzip
import io
import os
import random
import subprocess
import sys
import tempfile
import zipfile
import zlib

TEXT = open(__file__, 'rb').read()


def make_data():
    """Returns some that's easy to make smaller, or hard, or that has long and far repeats"""
    size = random.choice([0, 1, 2, 3, 10, 300, 5000, 70000, 200000, random.randrange(100000)])
    kind = random.randrange(7)

    if kind == 0:
        return random.randbytes(size)

    if kind == 1:
        return random.randbytes(1) * size

    if kind == 2:
        return bytes(random.choices(b'abc', k=size))

    if kind == 3:
        return TEXT[:size] * random.randrange(1, 60)

    # Some of these need codes that are longer than allowed
    if kind == 4:
        return bytes(random.choices(range(256), weights=[2.0 ** -(i % 40) for i in range(256)], k=size))

    if kind == 5:
        return random.randbytes(random.randrange(1, 200)) * random.randrange(1, 2000)

    data = bytearray()

    while len(data) < size:
        if data and random.random() < 0.7:
            start = len(data) - random.randrange(1, min(len(data), 40000) + 1)
            data += data[start:start + random.randrange(1, 300)]

        else:
            data += random.randbytes(random.randrange(1, 20))

    return bytes(data)


def write_gzip(data):
    """Returns it with any of the settings, and sometimes in two parts with zeros at the end"""
    def pack(part):
        ways = [zlib.Z_DEFAULT_STRATEGY, zlib.Z_FILTERED, zlib.Z_HUFFMAN_ONLY, zlib.Z_RLE, zlib.Z_FIXED]
        maker = zlib.compressobj(random.randrange(10), 8, 31, random.randrange(1, 10), random.choice(ways))
        return maker.compress(part) + maker.flush()

    if random.random() < 0.7:
        return pack(data)

    half = random.randrange(len(data) + 1)
    named = io.BytesIO()

    with gzip.GzipFile('tea.txt', 'wb', fileobj=named) as file:
        file.write(data[:half])

    return named.getvalue() + pack(data[half:]) + bytes(random.randrange(5))


def write_zip(data):
    out = io.BytesIO()
    has_front = random.random() < 0.3

    if has_front:
        out.write(b'#!/bin/sh\n')

    way = random.choice([zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED])

    with zipfile.ZipFile(out, 'a' if has_front else 'w', way, compresslevel=random.randrange(10)) as file:
        file.writestr('folder/', '')

        with file.open('é.txt', 'w', force_zip64=random.random() < 0.5) as one:
            one.write(data)

        file.comment = b'c' * random.randrange(5)

    return out.getvalue()


def read_zip(data):
    with zipfile.ZipFile(io.BytesIO(data)) as file:
        return file.read('é.txt')


def make_mistake(data):
    data = bytearray(data)

    for _ in range(random.randrange(1, 4)):
        # Often near the start or the end, where the sizes and names are
        near = random.choice([len(data), 60, 60])
        at = random.randrange(min(len(data), near)) if data else 0
        at = max(len(data) - 1 - at, 0) if random.random() < 0.5 else at
        kind = random.random()

        if kind < 0.7 and data:
            data[at] = random.choice([0, 1, 255, data[at] ^ 1 << random.randrange(8), random.randrange(256)])

        elif kind < 0.85:
            del data[at:at + random.choice([1, 2, 1000000])]

        else:
            data[at:at] = random.randbytes(random.randrange(1, 9))

    return bytes(data)


def main():
    madi, stdlib = sys.argv[1:3]
    seed, count = (int(a) for a in (sys.argv[3:] + ['1', '60'][len(sys.argv) - 3:]))
    random.seed(seed)
    problems, errors = [], 0

    with tempfile.TemporaryDirectory() as folder:
        def write(name, data):
            with open(os.path.join(folder, name), 'wb') as file:
                file.write(data)

        def read(name):
            with open(os.path.join(folder, name), 'rb') as file:
                return file.read()

        all_data = [make_data() for _ in range(count)]

        for i, data in enumerate(all_data):
            write(str(i), data)

            for kind, packed in ('gz', write_gzip(data)), ('zip', write_zip(data)):
                write(f'{i}.python-{kind}', packed)
                write(f'{i}-broken.python-{kind}', make_mistake(packed))

        program = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'pack.madi')
        done = subprocess.run([madi, '-l', stdlib, program, folder, str(count)], capture_output=True)

        if done.returncode != 0 or done.stderr:
            sys.exit(f'It failed with seed {seed}: ' + done.stderr.decode(errors='replace')[-3000:])

        for i, data in enumerate(all_data):
            with zipfile.ZipFile(os.path.join(folder, f'{i}.zip')) as file:
                if file.testzip() or file.read(f'ü{i}.txt') != data or file.read('a/b') != b'x%d' % i:
                    problems.append(f"{i}: Python can't read the zip from Madi")

            if gzip.decompress(read(f'{i}.gz')) != data:
                problems.append(f"{i}: Python can't read the gzip from Madi")

            for kind, read_it in ('gz', gzip.decompress), ('zip', read_zip):
                if read(f'{i}.python-{kind}.out') != b'Fine: ' + data:
                    problems.append(f"{i}: Madi can't read the {kind} from Python")

                found = read(f'{i}-broken.python-{kind}.out')

                if found.startswith(b'Error: '):
                    errors += 1
                    continue

                try:
                    right = read_it(read(f'{i}-broken.python-{kind}'))

                except Exception as error:
                    right = error

                # Python can't read zips that say they need a newer version, for example
                if found not in (b'Fine: ' + data, b'Fine: ' + right if isinstance(right, bytes) else b''):
                    problems.append(f'{i}: Madi reads a broken {kind}, and Python says {right!r:.80}')

    if problems:
        sys.exit('\n'.join(problems[:20]) + f'\n{len(problems)} problems with seed {seed}')

    print(f'Pack: {count} texts with seed {seed} are the same as in Python, and {errors} of {count * 2} broken ones an error')


if __name__ == '__main__':
    main()
