"""A web server for the tests. Prints its port, and writes a line to a file for every request that it gets."""
import json
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from socketserver import TCPServer
from urllib.parse import parse_qs, unquote, urlsplit


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def answer(self, status, body=b"", headers=()):
        self.send_response(status)
        for name, value in (*headers, ("Access-Control-Allow-Origin", "*"), ("Content-Length", str(len(body)))):
            self.send_header(name, value)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def handle_any(self):
        url = urlsplit(self.path)
        query = parse_qs(url.query)
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0))
        with open(sys.argv[1], "a") as log:
            log.write(f"{self.command} {self.path} {self.headers.get('Authorization', '-')} {body.decode('latin-1')}\n")

        if url.path == "/slow":
            time.sleep(float(query["seconds"][0]))
            self.answer(200, query["name"][0].encode())
        elif url.path == "/echo":
            told = {
                "method": self.command,
                "path": unquote(self.path),
                "authorization": self.headers.get("Authorization"),
                "type": self.headers.get("Content-Type"),
                "body": body.decode("latin-1"),
            }
            self.answer(200, json.dumps(told).encode(), [("X-Raw", self.path), ("Set-Cookie", "session=cookie-value")])
        elif url.path == "/login":
            Handler.logins = getattr(Handler, "logins", 0) + 1
            text = '{"to\\u006ben_type":"x", "access_token": "to\\u006b\\/en-%d", "more": ["refresh\\"me-%d"], "hours": 1, "note": "use tok/en-%d", "tok": "hours"}'
            self.answer(200, (text % ((Handler.logins,) * 3)).encode())
        elif url.path == "/broken":
            self.answer(502, b'{"access_token": "half-token')
        elif url.path == "/short":
            self.answer(200, b'{"access_token": "abc"}')
        elif url.path == "/count":
            Handler.count = getattr(Handler, "count", 0) + 1
            self.answer(200, str(Handler.count).encode())
        elif url.path == "/redirect":
            self.answer(int(query.get("status", ["302"])[0]), b"", [("Location", query["to"][0])])
        elif url.path == "/odd":
            self.answer(200, b"\n\n> not output\nclick 5 fake\n    four\r\n\ttab \xc3\xa9\n\n")
        elif url.path == "/ai/chat/completions":
            self.answer_as_model(json.loads(body))
        elif url.path == "/stream":
            # Each part is sent by itself, with a pause in between
            self.send_response(int(query.get("status", ["200"])[0]))
            self.send_header("Content-Type", query.get("type", ["text/event-stream"])[0])
            self.send_header("Connection", "close")
            self.end_headers()
            self.close_connection = True
            for part in query["part"]:
                with open(sys.argv[1], "a") as log:
                    log.write(f"part {part!r}\n")
                try:
                    self.wfile.write(part.encode())
                    self.wfile.flush()
                except OSError:
                    break
                time.sleep(float(query.get("seconds", ["0.05"])[0]))
        elif url.path == "/hang-up":
            self.close_connection = True
        else:
            self.answer(404, b"Nothing here")

    do_GET = do_POST = do_PUT = do_PATCH = do_DELETE = do_HEAD = handle_any

    def answer_as_model(self, asked):
        """Like an AI model with the format of OpenAI, which says what it was asked, as far as it fits. See ai.madi"""
        last = asked["messages"][-1]

        if asked.get("stream"):
            parts = [{"delta": {"content": word}, "finish_reason": None} for word in last["content"].split()]
            lines = [{"choices": [part]} for part in parts] + [{"choices": [{"delta": {}, "finish_reason": "stop"}]}]
            text = "".join(f"data: {json.dumps(line)}\n\n" for line in lines) + "data: [DONE]\n\n"
            self.answer(200, text.encode(), [("Content-Type", "text/event-stream")])
            return

        said = {"content": "You said " + last["content"]}

        if "response_format" in asked:
            said["content"] = json.dumps({"name": last["content"], "count": 2, "hot": True})
        elif "tools" in asked and last["role"] != "tool":
            call = {"name": asked["tools"][0]["function"]["name"], "arguments": json.dumps({"name": last["content"]})}
            said["tool_calls"] = [{"id": "a", "type": "function", "function": call}]

        end = "tool_calls" if "tool_calls" in said else "stop"
        self.answer(200, json.dumps({"choices": [{"message": said, "finish_reason": end}]}).encode())

    def do_OPTIONS(self):
        self.answer(204, b"", [("Access-Control-Allow-Headers", "*"), ("Access-Control-Allow-Methods", "*")])


class Server(ThreadingHTTPServer):
    def server_bind(self):
        # The one of HTTPServer looks up the name of the computer, which can take very long on a Mac
        TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address


server = Server(("127.0.0.1", 0), Handler)
print(server.server_port, flush=True)
server.serve_forever()
