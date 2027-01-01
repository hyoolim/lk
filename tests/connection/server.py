"""A server for the tests of Connection, which does what each line says. Prints its port once it's ready.

    say TEXT        answers with TEXT and the end of a line
    bytes COUNT     as many bytes, where the one at i is i * 7 % 256
    count COUNT     reads that many bytes, and says how many and what their sum is
    slowly COUNT    the same, but waits before it reads anything
    later TEXT      says it after half a second
    never           says nothing anymore
    bye TEXT        says TEXT and hangs up
    break           resets the connection
    inside NAME     the same as encrypt, but what both sides say until then comes in pieces with their size in front
    encrypt NAME    says ok, and encrypts with the certificate for NAME
    sneak NAME      the same, but says more before the encryption than it should

Usage: server.py path/to/folder/for/certificates
"""
import os
import socket
import ssl
import struct
import subprocess
import sys
import threading
import time

NAMES = {'localhost': 'DNS:localhost,IP:127.0.0.1,IP:0:0:0:0:0:0:0:1', 'elsewhere': 'DNS:elsewhere.example.com'}
folder = sys.argv[1]


def make_certificate(name):
    config = os.path.join(folder, name + '.conf')
    with open(config, 'w') as file:
        file.write(f'[req]\nprompt = no\ndistinguished_name = who\nx509_extensions = more\n[who]\nCN = {name}\n'
                   f'[more]\nsubjectAltName = {NAMES[name]}\nbasicConstraints = critical,CA:TRUE\n')
    subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '2', '-config', config, '-keyout',
                    os.path.join(folder, name + '.key'), '-out', os.path.join(folder, name + '.pem')],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def read_exactly(line, count):
    parts = []
    while count > 0:
        part = line.recv(min(count, 65536))
        if not part:
            break
        parts.append(part)
        count -= len(part)
    return b''.join(parts)


def read_line(line):
    text = b''
    while not text.endswith(b'\n'):
        byte = line.recv(1)
        if not byte:
            return None
        text += byte
    return text.decode().rstrip('\r\n')


def serve(line):
    while (text := read_line(line)) is not None:
        what, _, rest = text.partition(' ')
        if what == 'say':
            line.sendall(rest.encode() + b'\r\n')
        elif what == 'bytes':
            line.sendall(bytes(i * 7 % 256 for i in range(int(rest))))
        elif what in ('count', 'slowly'):
            if what == 'slowly':
                time.sleep(0.3)
            data = read_exactly(line, int(rest))
            line.sendall(f'{len(data)} {sum(data)}\n'.encode())
        elif what == 'later':
            time.sleep(0.5)
            line.sendall(rest.encode() + b'\r\n')
        elif what == 'never':
            time.sleep(60)
        elif what == 'bye':
            line.sendall(rest.encode())
            break
        elif what == 'break':
            line.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack('ii', 1, 0))
            break
        elif what in ('encrypt', 'sneak'):
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.load_cert_chain(os.path.join(folder, rest + '.pem'), os.path.join(folder, rest + '.key'))
            line.sendall(b'ok\r\n' + (b'and more\r\n' if what == 'sneak' else b''))
            line = context.wrap_socket(line, server_side=True)
        elif what == 'inside':
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.load_cert_chain(os.path.join(folder, rest + '.pem'), os.path.join(folder, rest + '.key'))
            line.sendall(b'ok\r\n')
            line = Inside(line, context)
    line.close()


class Inside:
    """An encrypted connection that was agreed on in pieces."""

    def __init__(self, line, context):
        self.line, self.came, self.goes = line, ssl.MemoryBIO(), ssl.MemoryBIO()
        self.inside = context.wrap_bio(self.came, self.goes, server_side=True)
        done = False
        while not done:
            self.came.write(read_exactly(line, int.from_bytes(read_exactly(line, 4), 'big')))
            try:
                self.inside.do_handshake()
                done = True
            except ssl.SSLWantReadError:
                pass
            said = self.goes.read()
            line.sendall(len(said).to_bytes(4, 'big') + said)

    def recv(self, count):
        while True:
            try:
                return self.inside.read(count)
            except ssl.SSLWantReadError:
                data = self.line.recv(65536)
                if not data:
                    return b''
                self.came.write(data)

    def sendall(self, data):
        while data:
            data = data[self.inside.write(data):]
            self.line.sendall(self.goes.read())

    def setsockopt(self, *what):
        self.line.setsockopt(*what)

    def close(self):
        self.line.close()


def serve_safely(line):
    try:
        serve(line)
    except (OSError, ValueError):
        line.close()


for name in NAMES:
    make_certificate(name)

server = socket.create_server(('127.0.0.1', 0))

# Nobody ever accepts what connects to this one
deaf = socket.create_server(('127.0.0.1', 0))

# This one has as many waiting as it allows, so connecting to it never ends
full = socket.create_server(('127.0.0.1', 0), backlog=1)
waiting = [socket.socket() for _ in range(16)]
for one in waiting:
    one.setblocking(False)
    one.connect_ex(full.getsockname())

print(server.getsockname()[1], deaf.getsockname()[1], full.getsockname()[1], flush=True)

while True:
    threading.Thread(target=serve_safely, args=(server.accept()[0],), daemon=True).start()
