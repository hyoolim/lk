"""Runs programs that send telemetry to a small collector, which reads it again and can be slow or refuse it.

tests/services/telemetry_test.madi does this with the real one.
Usage: telemetry.py path/to/madi path/to/stdlib
"""

import atexit
import contextlib
import http.client
import http.server
import os
import pathlib
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time

madi = [os.path.abspath(sys.argv[1]), "-l", os.path.abspath(sys.argv[2])]
folder = pathlib.Path(tempfile.mkdtemp())
plain = {n: v for n, v in os.environ.items() if not n.lower().endswith("_proxy") and not n.startswith("OTEL_")}


def parts(data):
    """Reads one message of Protocol Buffers as a list of (number, value)"""
    found, at = [], 0

    def whole():
        nonlocal at
        n = shift = 0
        while True:
            n |= (data[at] & 127) << shift
            at += 1
            shift += 7
            if data[at - 1] < 128:
                return n

    while at < len(data):
        key = whole()
        if key & 7 == 0:
            found.append((key >> 3, whole()))
        elif key & 7 == 1:
            found.append((key >> 3, data[at : at + 8]))
            at += 8
        else:
            size = whole()
            assert key & 7 == 2 and at + size <= len(data)
            found.append((key >> 3, data[at : at + size]))
            at += size
    return found


def get(data, number, default=b""):
    return next((v for n, v in parts(data) if n == number), default)


def value(data):
    ((kind, v),) = parts(data)
    if kind == 1:
        return v.decode()
    if kind == 2:
        return bool(v)
    return v - (v >> 63 << 64) if kind == 3 else struct.unpack("<d", v)[0]


def fields(data, number):
    return {get(f, 1).decode(): value(get(f, 2)) for n, f in parts(data) if n == number}


class Collector(http.server.BaseHTTPRequestHandler):
    spans, lines, asked, answers = [], [], [], []
    answer = staticmethod(lambda: (200, b""))

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        status, text = self.answer() if self.path.startswith("/v1/") else (200, b"x")
        self.asked.append((self.path, dict(self.headers)))
        if status == 200 and self.path.startswith("/v1/"):
            for _, resource in parts(body):
                about = fields(get(resource, 1), 1)
                for _, one in [p for p in parts(get(resource, 2)) if p[0] == 2]:
                    (self.read_span if self.path == "/v1/traces" else self.read_line)(one, about)

        # Madi may have given up waiting
        with contextlib.suppress(OSError):
            self.send_response(status)
            self.send_header("Content-Length", str(len(text)))
            self.end_headers()
            self.wfile.write(text)

    def do_GET(self):
        self.asked.append((self.path, dict(self.headers)))
        self.send_response(503 if "busy" in self.path else 200)
        self.send_header("Content-Length", "2")
        self.end_headers()
        self.wfile.write(b"ok")

    def read_span(self, s, about):
        status = get(s, 15, None)
        start, end = (struct.unpack("<Q", get(s, n))[0] / 1e9 for n in (7, 8))
        assert abs(start - time.time()) < 100 and start <= end < start + 100
        self.spans.append(
            {
                "trace": get(s, 1).hex(),
                "id": get(s, 2).hex(),
                "parent": get(s, 4).hex(),
                "name": get(s, 5).decode(),
                "kind": get(s, 6),
                "seconds": end - start,
                "fields": fields(s, 9),
                "problem": None if status is None else get(status, 2).decode(),
                "about": about,
            }
        )

    def read_line(self, s, about):
        self.lines.append((get(s, 3).decode(), value(get(s, 5)), fields(s, 6), get(s, 10).hex()))

    def log_message(self, *args):
        pass


server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Collector)
threading.Thread(target=server.serve_forever, daemon=True).start()
site = f"http://127.0.0.1:{server.server_port}"


def same(what, got, wanted):
    if got != wanted:
        printed = (folder / 'log').read_text() if (folder / 'log').exists() else ''
        shutil.rmtree(folder)
        sys.exit(f"FAILED: {what}\n  got:    {got!r}\n  wanted: {wanted!r}\n{last[0]}{printed}")


last = [""]


def forget():
    for kept in Collector.spans, Collector.lines, Collector.asked:
        kept.clear()


def run(code, *args, typed="", env=None, name="shop.madi", until=None):
    """Writes a program and runs it, and returns its status and what it printed. With until, there could still be more
    to type until someone asked for that address"""
    forget()
    (folder / name).write_text(code.replace("SITE", site))
    pipe = subprocess.PIPE
    started = subprocess.Popen(
        [*madi, *args, name], cwd=folder, env={**plain, **(env or {})}, stdin=pipe, stdout=pipe, stderr=pipe, text=True
    )
    if until:
        started.stdin.write(typed)
        started.stdin.flush()
        typed = None
        limit = time.time() + 30
        while not any(path == until for path, _ in Collector.asked) and time.time() < limit:
            time.sleep(0.02)
    printed, last[0] = started.communicate(typed, timeout=60)
    return started.returncode, printed, last[0]


def span(name):
    found = [s for s in Collector.spans if s["name"] == name]
    same(f"how many spans are called {name}, of {[s['name'] for s in Collector.spans]}", len(found), 1)
    return found[0]


# A program without steps, and values of all kinds
got = run(
    """
result := Telemetry.send_to('SITE/', 'tea shop', [['x-key', 'abc']]) {
    Telemetry.time('all') {
        Telemetry.add { a = 1; b = -1; c = 2 ** 40; d = -(2 ** 40); e = 0.1; f = -1234.5e10; g = 5e-320; h = True; i = '차'; j = [1, 2]; k = -(2 ** 62) - 2 ** 62 }
        Telemetry.add { a = 300; z = 'inf'.toNumber; n = 0.0 }
        first := Telemetry~time('first') { VirtualMachine.sleep(0.05); Log.info('in first') { n = 1.5 }; Web.fetch('SITE/one?key=hidden').status }
        second := Telemetry~time('second') { VirtualMachine.sleep(0.02); Web.fetch('SITE/busy') .status }
        writeLine(first + second)
        once { rescue { e | Nil }; Telemetry.time('no') { Web.fetch('http://127.0.0.1:1/') ; raise('Out of tea') } }
        Web.fetch(Web.Request { url = 'SITE/own', headers = [['traceparent', 'mine']] })
        Log.debug('not this')
    }
    Telemetry.add { nothing = 1 }
    'done'
}
writeLine(result, Telemetry.time('outside') { 5 }, Telemetry)
Log.error('outside')
"""
)
same("what it prints", (got[0], got[1]), (0, "703\ndone5Telemetry\n".replace("703", str(200 + 503))))
whole = span("all")
numbers = {"b": -1, "c": 2**40, "d": -(2**40), "e": 0.1, "f": -1234.5e10, "g": 5e-320, "h": True, "i": "차", "j": "1 2 "}
same("fields", whole["fields"], {**numbers, "k": -(2**63), "a": 300, "z": "inf", "n": 0.0})
same("the service", whole["about"]["service.name"], "tea shop")
same("its parent", (whole["parent"], whole["kind"], whole["problem"]), ("", 1, None))
for name in "first", "second", "no":
    same(f"parent of {name}", (span(name)["parent"], span(name)["trace"]), (whole["id"], whole["trace"]))
same("a longer time", 0.05 <= span("first")["seconds"] < 5, True)
same("an error", span("no")["problem"], "Out of tea")
gets = {s["fields"]["url.full"]: s for s in Collector.spans if s["name"] == "GET"}
same("where requests went", sorted(gets), ["http://127.0.0.1:1/", f"{site}/busy", f"{site}/one", f"{site}/own"])
one, busy, gone = gets[f"{site}/one"], gets[f"{site}/busy"], gets["http://127.0.0.1:1/"]
same("who asked", [one["parent"], busy["parent"], gone["parent"]], [span(n)["id"] for n in ("first", "second", "no")])
same("a request", one["fields"]["server.address"], "127.0.0.1")
same("that worked", (one["problem"], one["kind"], one["fields"]["http.response.status_code"]), (None, 3, 200))
same("that failed", (busy["problem"], busy["fields"]["error.type"]), ("", "503"))
same("without an answer", (gone["problem"] != "", gone["fields"]["error.type"]), (True, "no answer"))
sent = {path: headers for path, headers in Collector.asked}
same("what the other side learns", sent["/one?key=hidden"]["traceparent"], f"00-{one['trace']}-{one['id']}-01")
same("its own header stays", sent["/own"]["traceparent"], "mine")
same("headers", (sent["/v1/traces"]["x-key"], sent["/v1/logs"]["x-key"]), ("abc", "abc"))
same("lines", Collector.lines, [("info", "in first", {"n": 1.5}, span("first")["id"])])

# Settings from outside
settings = {
    "OTEL_EXPORTER_OTLP_ENDPOINT": site,
    "OTEL_EXPORTER_OTLP_HEADERS": "authorization=Basic%20a+b==,x-two=2",
    "OTEL_RESOURCE_ATTRIBUTES": "deployment.environment.name=test,service.name=no",
}
code = "Telemetry.send_as('tea') { Telemetry.time('x') { Nil }; raise('Gone') }"
got = run(code, env=settings)
same("an error outside", (got[0] != 0, "Gone" in got[2]), (True, True))
same("its line", Collector.lines, [("error", "Gone", {}, "")])
about = span("x")["about"]
same("settings", (about["service.name"], about["deployment.environment.name"]), ("tea", "test"))
same("headers from outside", [Collector.asked[0][1][n] for n in ("authorization", "x-two")], ["Basic a+b==", "2"])
run(code, env={**settings, "OTEL_SERVICE_NAME": "coffee"})
same("the name from outside", span("x")["about"]["service.name"], "coffee")
got = run("Telemetry.send_to('http://example.com', 'x', [['key', 'k']]) { Nil }")
same("a key that others could read", "has to go to an address with https://" in got[2], True)

# A collector that's busy, says no, takes only a part or is gone
code = "Telemetry.send_to('SITE', 'x') { Telemetry.time('a') { Log.info('b') }; writeLine('ok') }"
answers = [(503, b""), (429, b""), (200, b""), (200, b"")]
Collector.answer = staticmethod(lambda: answers.pop(0))
got = run(code)
same("trying again", (got[1], len(Collector.asked), "Cannot" in got[2]), ("ok\n", 4, False))
same("everything arrived", (len(Collector.spans), len(Collector.lines)), (1, 1))
Collector.answer = staticmethod(lambda: (401, b"\x12\x08Bad key!"))
got = run(code)
same("a wrong key", got[2].split("Z INFO    b\n")[1], f"Cannot send telemetry to {site}: it answered 401: Bad key!\n")
same("only once", len(Collector.asked), 2)
Collector.answer = staticmethod(lambda: (200, b"\x0a\x0b\x08\x01\x12\x07Too old"))
got = run(code)
same("only a part", got[2].count(f"{site} did not take all telemetry: Too old\n"), 1)
Collector.answer = staticmethod(lambda: (200, b""))
start = time.time()
got = run(code.replace("SITE", "http://127.0.0.1:1"))
same("nobody there", (got[0], got[1], got[2].count("Cannot send telemetry")), (0, "ok\n", 1))
same("not for long", time.time() - start < 20, True)


def slowly():
    """Answers once the program is through with everything"""
    limit = time.time() + 50
    while not any(path == "/over" for path, _ in Collector.asked) and time.time() < limit:
        time.sleep(0.02)
    return 200, b""


Collector.answer = staticmethod(slowly)
got = run("Telemetry.send_to('SITE', 'x') { 10000.times { Telemetry.time('a') { Nil } }; Web.fetch('SITE/over') }")
Collector.answer = staticmethod(lambda: (200, b""))
same("most of it", len(Collector.spans) > 8000, True)
same("a lot at once", (got[0], got[2].count("leaves something out")), (0, 1))

# Programs with steps
shop = """
Add := action { name : String }
count := 0
on('order') { |
    count += 1
    writeLine("Order {count}")
    writeLine()
    write('half')
    fetch('SITE/stock?kind=1') { r | writeLine('Stock ', r.status); fetch('SITE/busy') { r | Nil } }
}
on(Add) { a | writeLine('Added ', a.name) }
on('many') { | count = 10; writeLine('never seen') }
on('crash') { | raise('Boom') }
on('later') { | sleep(0.2); writeLine('Later') }
always('few orders') { count < 5 }
"""
typed = 'order\nmany\nAdd {"name": "private"}\n'
for command in "run", "record":
    got = run(shop, command, "--web", site, "--telemetry", site, typed=typed, until="/busy")
    same(f"madi {command}", (got[0], "never seen" in got[1]), (0, False))
    order, bad = span("click order"), span("click many")
    same("a step", (order["kind"], order["parent"], order["about"]["service.name"]), (1, "", "shop"))
    gets = {s["fields"]["url.full"]: s for s in Collector.spans if s["name"] == "GET"}
    stock, busy = gets[f"{site}/stock"], gets[f"{site}/busy"]
    replies = [s for s in Collector.spans if s["name"] == "reply"]
    same("its request", (stock["parent"], stock["trace"]), (order["id"], order["trace"]))
    same("replies", sorted(r["parent"] for r in replies), sorted([stock["id"], busy["id"]]))
    same("what came of a reply", (busy["parent"] in [r["id"] for r in replies], busy["trace"]), (True, order["trace"]))
    same("refused", (bad["problem"], bad["fields"]["madi.refused"]), ("few orders", "few orders"))
    same("an action", span("do Add")["fields"], {"madi.step": "do"})
    printed = [(level, text) for level, text, _, parent in Collector.lines if parent == order["id"]]
    same("what it printed", printed, [("info", "Order 1"), ("info", "half")])
    same("start and end", [span(n)["parent"] for n in ("start", "end")], ["", ""])
text = next(folder.glob("*.gibo")).read_text()
same("the recording has nothing of it", [w for w in ("traceparent", "v1/", order["trace"]) if w in text], [])
forget()
done = subprocess.run([*madi, "replay", *[p.name for p in folder.glob("*.gibo")]], cwd=folder, env=plain, capture_output=True)
same("a replay sends nothing", (done.returncode, Collector.asked), (0, []))
got = run(shop, "run", "--telemetry", site, typed="crash\norder\n")
same("an error", (got[0], span("click crash")["problem"].startswith("Boom")), (1, True))
same("its line", [(level, text[:4], parent) for level, text, _, parent in Collector.lines], [("error", "Boom", span("click crash")["id"])])
got = run(shop.replace("count < 5", "count < 1"), "run", "--web", site, "--rules", "mark", "--telemetry", site, typed="order\n")
same("a broken rule", [text for level, text, _, _ in Collector.lines if level == "warning"], ["Broken rule: few orders"])
got = run(shop.replace("count < 5", "count < 1"), "run", "--web", site, "--rules", "stop", "--telemetry", site, typed="order\n")
same("and stopping there", (got[0], span("click order")["name"]), (1, "click order"))
got = run(shop, "run", "--telemetry", "nowhere", typed="later\n")
same("not an address", (got[0], got[2].startswith("Cannot send telemetry to nowhere: ")), (1, True))

# While it waits for someone to type, what it has goes out
forget()
waiting = subprocess.Popen(
    [*madi, "run", "--telemetry", site, "shop.madi"], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, cwd=folder, env=plain
)
waiting.stdin.write(b"later\n")
waiting.stdin.flush()
limit = time.time() + 30
while not any(s["name"] == "click later" for s in Collector.spans) and time.time() < limit:
    time.sleep(0.05)
span("click later")
waiting.stdin.close()
same("the end", waiting.wait(30), 0)

# Pages. A visit goes on until it's answered, also if that needs a reply from elsewhere first
pages = """
on(Get('/orders/{id}')) { r | r.at('id') == '5' ? { Reply { status = 500 } } ! { "Order {r.at('id')}" } }
on(Get('/slow')) { fetch('SITE/stock').body }
on(Get('/broken')) { raise('Boom') }
"""
(folder / "pages.madi").write_text(pages.replace("SITE", site))
forget()
log = open(folder / "log", "w")
open_site = subprocess.Popen(
    [*madi, "run", "--port", "0", "--web", site, "--telemetry", site, "pages.madi"],
    stdin=subprocess.DEVNULL, stdout=log, stderr=log, cwd=folder, env=plain,
)
atexit.register(open_site.kill)
limit = time.time() + 30
while not (found := re.search(r"Open http://localhost:(\d+)", (folder / "log").read_text())) and time.time() < limit:
    time.sleep(0.05)
last[0] = ''
if not found:
    sys.exit("FAILED: no server\n" + (folder / "log").read_text())


def visit(path, headers={}):
    client = http.client.HTTPConnection("127.0.0.1", int(found[1]), timeout=30)
    client.request("GET", path, headers=headers)
    return client.getresponse().status


above = "00-" + "ab" * 16 + "-" + "cd" * 8 + "-01"
same("visits", [visit("/orders/7?key=hidden", {"traceparent": above}), visit("/orders/5"), visit("/slow")], [200, 500, 200])
same("one that breaks", visit("/broken", {"traceparent": "00-nonsense"}), 500)
while sum(s["kind"] == 2 for s in Collector.spans) < 4 and time.time() < limit:
    time.sleep(0.05)
open_site.send_signal(signal.SIGINT)
open_site.wait(30)
seven, five = (next(s for s in Collector.spans if s["fields"].get("url.path") == f"/orders/{n}") for n in (7, 5))
same("a visit", (seven["name"], seven["kind"], seven["trace"], seven["parent"]), ("GET /orders/{id}", 2, "ab" * 16, "cd" * 8))
same("its fields", {n: seven["fields"][n] for n in ("http.route", "http.response.status_code")}, {"http.route": "/orders/{id}", "http.response.status_code": 200})
same("one that failed", (five["problem"], five["fields"]["error.type"], five["parent"]), ("", "500", ""))
slow = span("GET /slow")
same("a visit that waits", slow["seconds"] >= span("GET")["seconds"] and span("GET")["parent"] == slow["id"], True)
same("an error in one", "Boom" in span("GET /broken")["problem"], True)

shutil.rmtree(folder)
print("telemetry: all passed")
