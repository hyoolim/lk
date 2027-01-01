"""The service of tea.yaml for run.sh. Prints its port, and writes a line to a file for every request that it gets."""
import json
import os
import sys
from http.server import BaseHTTPRequestHandler
from socketserver import TCPServer

TEA = {"id": "t1", "name": "Sencha", "color": "blue", "price": 4.5, "added": "2026-12-31T09:30:00Z", "parent": None, "_links": {"self": "/t1"}}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def answer(self, status, body):
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def handle_any(self):
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0)).decode()
        key = self.headers.get("Authorization", "-")
        with open(sys.argv[1], "a") as log:
            log.write(f"{self.command} {self.path} {key} {body}\n")

        path = self.path.split("?")[0]

        if path == "/tea.yaml":
            with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "tea.yaml"), "rb") as spec:
                self.answer(200, spec.read())
        elif path == "/v1/login":
            self.answer(200, b'{"access-token": "token-of-jo"}')
        elif key not in ("Bearer key-of-tea", "Bearer token-of-jo"):
            self.answer(401, b'{"message": "Who are you?"}')
        elif path == "/v1/teas" and self.command == "GET":
            self.answer(200, json.dumps([TEA]).encode())
        elif path == "/v1/teas":
            self.answer(201, json.dumps({**TEA, **json.loads(body)}).encode())
        elif path == "/v1/teas/wrong":
            self.answer(200, json.dumps({**TEA, "price": None}).encode())
        else:
            self.answer(404, b'{"message": "There is no such tea"}')

    do_GET = do_POST = handle_any


with TCPServer(("127.0.0.1", 0), Handler) as server:
    print(server.server_address[1], flush=True)
    server.serve_forever()
