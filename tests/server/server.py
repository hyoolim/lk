"""Talks to madi server like an editor does. Usage: server.py path/to/madi path/to/stdlib

A ^ in the code of a test is where the cursor is, and isn't part of the code."""

import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

MADI, LIBRARY = [os.path.abspath(p) for p in sys.argv[1:3]]
failed = 0


class Server:
    def __init__(self, folder, **about):
        self.folder = folder
        self.process = subprocess.Popen([MADI, '-l', LIBRARY, 'server'], cwd='/', stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.last = 0
        self.mistakes = {}
        self.said = self.ask('initialize', {**(about or {'rootUri': self.uri('')}), 'capabilities': {}})
        self.tell('initialized', {})

    def uri(self, name):
        return Path(self.folder, name).as_uri()

    def send(self, message):
        data = json.dumps({'jsonrpc': '2.0', **message}, ensure_ascii=False).encode()
        self.process.stdin.write(b'Content-Length: %d\r\n\r\n' % len(data) + data)
        self.process.stdin.flush()

    def tell(self, method, params):
        self.send({'method': method, 'params': params})

    def read(self):
        size = 0
        while line := self.process.stdout.readline().strip():
            if line.lower().startswith(b'content-length:'):
                size = int(line.split(b':')[1])
        message = json.loads(self.process.stdout.read(size))
        if message.get('method') == 'textDocument/publishDiagnostics':
            self.mistakes[message['params']['uri']] = message['params']['diagnostics']
        return message

    def ask(self, method, params):
        self.last += 1
        self.send({'id': self.last, 'method': method, 'params': params})
        while True:
            message = self.read()
            if message.get('id') == self.last:
                return message

    def open(self, name, code):
        """Gives the place of the ^"""
        self.tell('textDocument/didOpen', {'textDocument': {
            'uri': self.uri(name), 'languageId': 'madi', 'version': 1, 'text': code.replace('^', '')}})
        return self.place(name, code)

    def place(self, name, code):
        before = code.partition('^')[0].split('\n')
        return {'textDocument': {'uri': self.uri(name)},
                'position': {'line': len(before) - 1, 'character': len(before[-1].encode('utf-16-le')) // 2}}

    def wait(self, name):
        self.mistakes.pop(self.uri(name), None)
        while self.uri(name) not in self.mistakes:
            self.read()
        return self.mistakes[self.uri(name)]


def same(name, got, wanted):
    global failed
    if got != wanted:
        failed += 1
        print(f'FAILED: {name}\n  got    {got!r}\n  wanted {wanted!r}')


def marked(code, r):
    """What's in a range"""
    lines = [line.encode('utf-16-le') for line in code.replace('^', '').split('\n')]
    start, end = r['start'], r['end']
    if start['line'] != end['line']:
        return '(many lines)'
    return lines[start['line']][start['character'] * 2:end['character'] * 2].decode('utf-16-le')


def spots(ranges):
    return sorted((r['start']['line'], r['start']['character']) for r in ranges)


def changed(code, edits):
    lines = [line.encode('utf-16-le') for line in code.replace('^', '').split('\n')]
    for e in sorted(edits, key=lambda e: (e['range']['start']['line'], e['range']['start']['character']), reverse=True):
        line, a, b = e['range']['start']['line'], e['range']['start']['character'] * 2, e['range']['end']['character'] * 2
        lines[line] = lines[line][:a] + e['newText'].encode('utf-16-le') + lines[line][b:]
    return '\n'.join(l.decode('utf-16-le') for l in lines)


SHOP = """# What a tea costs
Price := Number.from(0)
Tea := type { name : String; price : Price }

# Adds up what's ordered
cost := { tea : Tea, count : Integer -> Number |
    all := tea.price * count
    all
}
cost += { tea : Tea | cost(tea, 1) }
chai := Tea { name = 'Chai'; price = 5 }
writeLine("마디 😀 {cost(chai, 2)}", cost(chai))
"""


def test(folder):
    s = Server(folder)
    can = s.said['result']['capabilities']
    same('abilities', all(can.get(k) for k in ('hoverProvider', 'definitionProvider', 'renameProvider', 'completionProvider')), True)

    # Mistakes, at the word
    code = "total := 5\nwriteLine('😀', totl)\n"
    s.open('typo.madi', code)
    found = s.wait('typo.madi')
    same('one mistake', [m['message'] for m in found], ['Unknown word totl. Did you mean total?'])
    same('its place', marked(code, found[0]['range']), 'totl')
    s.tell('textDocument/didChange', {'textDocument': {'uri': s.uri('typo.madi'), 'version': 2}, 'contentChanges': [{'text': code.replace('totl', 'total')}]})
    same('no mistake anymore', s.wait('typo.madi'), [])
    s.tell('textDocument/didChange', {'textDocument': {'uri': s.uri('typo.madi'), 'version': 3}, 'contentChanges': [{'text': 'f := {\n  1\n'}]})
    same('broken code', [(m['message'], m['range']['start']['line']) for m in s.wait('typo.madi')], [('Cannot find } to close function', 0)])
    s.tell('textDocument/didClose', {'textDocument': {'uri': s.uri('typo.madi')}})
    same('closed', s.wait('typo.madi'), [])

    # Definitions
    def definition(code, name='one.madi'):
        r = s.ask('textDocument/definition', s.open(name, code))
        r = r['result']
        return r and [(os.path.basename(x['uri']), x['range']['start']['line'], x['range']['start']['character']) for x in (r if isinstance(r, list) else [r])]

    same('a function', definition(SHOP.replace('{cost(chai', '{co^st(chai')), [('one.madi', 5, 0)])
    same('an argument', definition(SHOP.replace('tea.price *', 'te^a.price *')), [('one.madi', 5, 10)])
    same('a field', definition(SHOP.replace('tea.price *', 'tea.pr^ice *')), [('one.madi', 2, 29)])
    same('a field that is given', definition(SHOP.replace("price = 5", "pri^ce = 5")), [('one.madi', 2, 29)])
    same('a type', definition(SHOP.replace("price : Price", "price : Pri^ce")), [('one.madi', 1, 0)])
    same('right after a word', definition(SHOP.replace('{cost(chai', '{cost^(chai')), [('one.madi', 5, 0)])
    same('the library', definition("write^Line(1)"), None)
    same('nothing', definition("5 ^+ 5"), [])
    same('an item of a list', definition("[low, high] := [1, 2]\nhi^gh"), [('one.madi', 0, 6)])
    same('an argument with a default', definition("f := { n := 1, by : Integer = n | n + b^y }"), [('one.madi', 0, 15)])
    same('an argument in a default', definition("f := { n := 1, by : Integer = ^n | n + by }"), [('one.madi', 0, 7)])
    same('a method', definition("Dog := type {\n    bark := { | 'woof' }\n}\nDog { } .ba^rk"), [('one.madi', 1, 4)])
    same('the inner one', definition("x := 1\nf := { x | x + 1 }\nf(^x)"), [('one.madi', 0, 0)])
    same('the argument', definition("x := 1\nf := { x | ^x + 1 }\nf(x)"), [('one.madi', 1, 7)])

    # Modules, and files that share their names
    os.makedirs(folder + '/store')
    Path(folder, 'store/prices.madi').write_text('# From the list\nprice := { name : String | 4 + tax }\n')
    Path(folder, 'store/taxes.madi').write_text('tax := 1\n')
    Path(folder, 'main.madi').write_text("store := use('store')\nwriteLine(store.price('tea'))\n")
    same('from two objects', definition("A := type { go := { | 1 } }\nB := type { go := { | 2 } }\nf := { x | x.g^o }"), [('one.madi', 0, 12), ('one.madi', 1, 12)])
    same('in a module', definition("store := use('store')\nstore.pri^ce('tea')"), [('prices.madi', 1, 0)])
    same('the module', definition("store := use('sto^re')"), [('prices.madi', 0, 0), ('taxes.madi', 0, 0)])
    same('in another file of the folder', definition('price := { name : String | 4 + ta^x }', 'store/prices.madi'), [('taxes.madi', 0, 0)])
    same('no mistakes in there', s.wait('store/prices.madi'), [])
    s.tell('textDocument/didClose', {'textDocument': {'uri': s.uri('store/prices.madi')}})

    # Uses
    def references(code, all=True):
        place = s.open('one.madi', code)
        return spots(x['range'] for x in s.ask('textDocument/references', {**place, 'context': {'includeDeclaration': all}})['result'])

    code = SHOP.replace('{cost(chai', '{co^st(chai')
    same('all uses', references(code), [(5, 0), (9, 0), (9, 22), (11, 18), (11, 35)])
    same('without the definition', references(code, False), [(9, 0), (9, 22), (11, 18), (11, 35)])
    same('uses of nothing', references('5 ^+ 5'), [])
    same('uses of the library', references('write^Line(1)'), [])
    place = s.open('store/taxes.madi', 'ta^x := 1\n')
    used = s.ask('textDocument/references', {**place, 'context': {'includeDeclaration': True}})['result']
    same('uses in other files', sorted(os.path.basename(x['uri']) for x in used), ['prices.madi', 'taxes.madi'])

    # Renaming
    def rename(code, name, file='one.madi'):
        r = s.ask('textDocument/rename', {**s.open(file, code), 'newName': name})
        if 'error' in r:
            return r['error']['message']
        changes = r['result']['changes']
        if list(changes) != [s.uri(file)]:
            return {os.path.basename(u): len(e) for u, e in changes.items()}
        return changed(code, changes[s.uri(file)])

    same('rename a function', rename(SHOP.replace('{cost(chai', '{co^st(chai'), 'price_of'), SHOP.replace('cost', 'price_of').replace('a tea price_ofs', 'a tea costs'))
    same('rename an argument', rename('f := { ^a, b | c := a + b; { a | a } }\na := 5', 'first'), 'f := { first, b | c := first + b; { a | a } }\na := 5')
    same('rename in other files', rename('price := { name : String | 4 + ta^x }', 'rate', 'store/prices.madi'), {'prices.madi': 1, 'taxes.madi': 1})
    same('rename what a module gives', rename('# From the list\npri^ce := { name : String | 4 + tax }\n', 'cost', 'store/prices.madi'), {'prices.madi': 1, 'main.madi': 1})
    same('a name that is there', rename('a := 1\n^b := 2\na + b', 'a').startswith('a already means'), True)
    same('a name that would be caught', rename('^x := 1\nf := { y | x + y }', 'y').startswith('y already means'), True)
    same('a name that would catch others', rename('x := 1\nf := { ^y | x + y }', 'x').startswith('x already means'), True)
    same('not a name', rename('^x := 1', 'a b').startswith("'a b' can't be a name"), True)
    same('a capital letter', rename('^x := 1', 'X').startswith('A name with a capital letter'), True)
    same('a field', rename(SHOP.replace('tea.price *', 'tea.pr^ice *'), 'cost').startswith('.price can be a part of anything'), True)
    same('from the library', rename('write^Line(1)', 'say'), 'writeLine is not from this program')
    same('a word between blocks', rename('f := { a, ^b | a() }\nf { 1 } b { 2 }', 'c').startswith('b is also a word between blocks'), True)

    same('a name that the library has there', rename('f := { | ^a := 1; writeLine(a) }', 'writeLine'), 'writeLine already means something else there')
    within = Path(LIBRARY, 'log.madi')
    code = within.read_text()
    first = next(l for l in code.split('\n') if ' := ' in l and l[0].isalpha())
    same('a file of the library', rename(code.replace(first, '^' + first, 1), 'other', str(within)).endswith('is from the library'), True)
    same('no name', rename('5 + 5 ^ ', 'a'), 'There is no name here that Madi knows')
    can_rename = s.ask('textDocument/prepareRename', s.open('one.madi', 'to^tal := 5\n'))['result']
    same('can be renamed', (can_rename['placeholder'], marked('total := 5', can_rename['range'])), ('total', 'total'))
    same('cannot be renamed', 'error' in s.ask('textDocument/prepareRename', s.open('one.madi', 'write^Line(1)\n')), True)

    # Hover
    def hover(code):
        r = s.ask('textDocument/hover', s.open('one.madi', code))['result']
        return r and r['contents']['value'].replace('```madi\n', '').replace('\n```', '')

    same('hover over a function', hover(SHOP.replace('{cost(chai', '{co^st(chai')),
         "cost := { tea : Tea, count : Integer -> Number }\ncost += { tea : Tea }\n\nAdds up what's ordered")
    same('hover over a variable', hover(SHOP.replace('cost(chai))', 'cost(ch^ai))')), 'chai : Tea')
    same('hover over an argument', hover(SHOP.replace('* count', '* cou^nt')), 'count : Integer')
    same('hover over a type', hover(SHOP.replace('chai := Tea', 'chai := T^ea')), 'Tea := type { name : String; price : Price }')
    same('hover over a field', hover(SHOP.replace('tea.price *', 'tea.pr^ice *')), 'price : Price')
    same('hover over a method', hover("'a'.rep^lace('a', 'b')").startswith('String.replace('), True)
    same('hover over what the library has', hover("write^Line(1)").startswith('writeLine(...)'), True)
    same('hover over a rule', hover("nev^er('x') { False }").startswith('never\n\nA rule'), True)
    same('hover over nothing', hover('5 + 5 ^ '), None)
    dog = "Dog := type {\n    # Makes a noise\n    # or two\n    bark := { times : Integer, loud? | 'woof' ** times }\n    age := 5\n}\nd := Dog { }\n"
    same('hover over your own method', hover(dog + 'd.ba^rk(2)'), 'bark := { times : Integer, loud? }\n\nMakes a noise\nor two')
    same('hover where the method is', hover(dog.replace('bark', 'ba^rk')), 'bark := { times : Integer, loud? }\n\nMakes a noise\nor two')
    same('hover over a slot', hover(dog + 'd.a^ge'), 'age')
    same('hover over a method of two', hover(dog + 'Cat := type { bark := { | 1 } }\nx := { a | a.ba^rk(2) }'), None)
    same('hover over a method that only Madi has', hover("[1].res^erve(5)"), None)
    same('hover over a method without a manual', hover("'a'._byte^_size").startswith('String._byte_size'), True)
    same('hover over a function without arguments', hover('f^ := { | 5 }'), 'f := { }')
    same('hover over one with a text in it', hover('f^ := { a : one_of("{1}|", "}") | a }'), 'f := { a : one_of("{1}|", "}") }')
    same('hover over an argument without a type', hover('f := { a | ^a }'), 'a')
    same('hover over an argument with a longer type', hover('f := { a : List(Integer), b | ^a }'), 'a : List(Integer)')
    same('hover over a number', hover('a^ := 5'), 'a : Integer')
    same('hover over a list', hover('a^ := [1, 2]'), 'a : List of Integer')
    same('hover over a list of lists', hover('a^ := [[1], [2]]'), 'a : List of List')
    same('hover over a list with anything', hover("a^ := [1, 'b']"), 'a : List')
    same('hover over Nil', hover('a^ := Nil'), 'a : Nil')
    same('hover over something else', hover('a^ := readLine'), 'a := readLine')
    same('hover over an object', hover('a^ := Web'), 'a : Web')
    same('hover over some values', hover("# Of a cup\nSize^ := one_of('small', 'large')"), "Size := one_of('small', 'large')\n\nOf a cup")
    same('hover over a long type', hover('T^ := type {\n' + ''.join(f'    a{i} : Integer\n' for i in range(20)) + '}').count('\n'), 12)
    same('hover over a type with a margin', hover('f := { |\n    T^ := type {\n        a : Integer\n    }\n    T\n}'), 'T := type {\n    a : Integer\n}')
    same('hover over a module', hover("store := use('sto^re')"), 'Module of `prices.madi`, `taxes.madi`')
    same('hover over what has a module', hover("sto^re := use('store')"), 'store : module')
    same('hover over what a module gives', hover("store := use('store')\nstore.pri^ce('a')"), 'price := { name : String }\n\nFrom the list')
    same('hover over an object of the library', hover('x := JS^ON'), 'JSON')

    # Completion
    same('hover over a field of money', hover("5.usd.cur^rency"), None)
    same('hover over an element', hover("on(Get('/')) { page { bo^dy { } } }"), None)
    same('hover over a condition', hover('a^ := 1 != 2'), 'a : Boolean')
    same('hover over a method of Nil', hover('Nil.toS^tring'), None)
    same('hover over a record', hover(SHOP + 'x^ := chai'), 'x : Tea')
    same('hover over two cases', hover('f := { a : Integer | a }\nf += { s : String | s }\nf^(5)'), 'f := { a : Integer }\nf += { s : String }')
    same('hover over what can be Nil', hover('f := { a : Integer? | a^ }'), 'a : Integer?')
    same('hover over an error', hover("raise('a^')"), None)

    def complete(code):
        r = s.ask('textDocument/completion', s.open('one.madi', code))['result']
        return [i['label'] for i in sorted(r, key=lambda i: i['sortText'])]

    same('fields', complete(SHOP + 'chai.^')[:2], ['name', 'price'])
    same('fields in the middle of broken code', complete(SHOP + 'on("x") { if(chai.^\n\nf := { 1 }')[:2], ['name', 'price'])
    same('methods', 'replace' in complete("'a'.re^"), True)
    same('nothing private', [n for n in complete("'a'.^") if n.startswith('_')], [])
    names = complete(SHOP + 'f := { mine | ^ }')
    same('the closest name', names[0], 'mine')
    same('names around', {'mine', 'cost', 'chai', 'Tea', 'writeLine'} <= set(names), True)
    same('fields that are missing', complete(SHOP + "Tea { name = 'x'; ^ }")[0], 'price')
    same('no fields as a value', 'price' in complete(SHOP + "Tea { name = ^ }"), False)
    same('what is in a module', complete("store := use('store')\nstore.^"), ['price', 'tax'])
    same('a method of anything', complete('Dog := type { bark := { | 1 } }\nf := { a | a.^ }'), ['bark'])
    same('methods of a type', 'with' in complete(SHOP + 'Tea.^'), True)
    same('methods of a decimal', 'round' in complete('x := 1.5.decimal\nx.^'), True)
    same('fields of money', complete('x := 5.usd\nx.^')[:2], ['currency', 'units'])
    same('after a condition', 'toCode' in complete('x := 1 == 2\nx.^'), True)
    same('in a list', 'chai' in complete(SHOP + 'x := [1, (2 + ^'), True)
    same('after a value in a text', complete(SHOP + 'x := "{chai.name} {chai.^')[:1], ['name'])
    same('fields in a block of a field', 'price' in complete(SHOP + 'Tea { name = { | ^ }() }')[:1], False)
    same('the name of a field', complete('T := type { a^ : Integer }'), complete('T := type { a^ : Integer }'))
    same('in a text', complete("'a ^'"), [])
    same('in a value of a text', complete(SHOP + '"{chai.^}"')[:1], ['name'])
    same('in a comment', complete("# a ^"), [])
    same('in a number', complete("x := 1.5^"), [])
    same('a rule', 'never' in complete("on('x') { 1 }\n^"), True)

    # The names in a file
    s.open('one.madi', SHOP)
    listed = s.ask('textDocument/documentSymbol', {'textDocument': {'uri': s.uri('one.madi')}})['result']
    same('names', [x['name'] for x in listed], ['Price', 'Tea', 'cost', 'chai'])
    s.open('taken.madi', "[low, [_, mid : Integer], others...] := [1, [2, 3], 4]\nf := { n := low | n }")
    taken = s.ask('textDocument/documentSymbol', {'textDocument': {'uri': s.uri('taken.madi')}})['result']
    same('names of items', [x['name'] for x in taken], ['low', 'mid', 'others', 'f'])
    same('names of fields', [x['name'] for x in listed[1]['children']], ['name', 'price'])

    s.open('kinds.madi', '''store := use('store')
Stage := one_of('a', 'b')
Few := Integer.where('few') { n | n < 5 }
Most := 5
on('add') { 1 }
on(Stage) { 1 }
Dog := type { bark := { | 1 } }
Dog.extend { inner := { | 1 } }
tea := 5
''')
    ask = lambda: [(x['name'], x['kind']) for x in s.ask('textDocument/documentSymbol', {'textDocument': {'uri': s.uri('kinds.madi')}})['result']]
    wanted = [('store', 2), ('Stage', 5), ('Few', 5), ('Most', 14), ("on add", 24), ('on Stage', 24), ('Dog', 5), ('inner', 12), ('tea', 13)]
    same('kinds of names', ask(), wanted)
    s.tell('textDocument/didChange', {'textDocument': {'uri': s.uri('kinds.madi'), 'version': 2}, 'contentChanges': [{'text': 'f := {'}]})
    same('names while the code is broken', ask(), wanted)

    # Formatting
    s.open('one.madi', 'x:=1')
    edits = s.ask('textDocument/formatting', {'textDocument': {'uri': s.uri('one.madi')}, 'options': {}})['result']
    same('format', [e['newText'] for e in edits], ['x := 1\n'])
    s.open('one.madi', 'x:=(1')
    same('format broken code', s.ask('textDocument/formatting', {'textDocument': {'uri': s.uri('one.madi')}, 'options': {}})['result'], [])

    # What goes wrong in here doesn't end it
    same('a request without a place', s.ask('textDocument/hover', {})['error']['code'], -32603)
    s.tell('textDocument/didOpen', {})
    s.tell('textDocument/didSave', {'textDocument': {'uri': s.uri('one.madi')}})
    same('goes on', hover('a^ := 5'), 'a : Integer')

    # Something it doesn't know, and the end
    same('unknown', s.ask('textDocument/zork', {})['error']['code'], -32601)
    same('shutdown', s.ask('shutdown', None)['result'], None)
    s.tell('exit', None)
    same('exit status', s.process.wait(10), 0)
    same('what went wrong', s.process.stderr.read().decode().split('\n')[0].startswith('madi server: textDocument/hover: '), True)

    # An editor with folders instead of one, which goes away without saying so
    s = Server(folder, workspaceFolders=[{'uri': Path(folder).as_uri(), 'name': 'a b'}])
    same('with folders', definition("store := use('sto^re')"), [('prices.madi', 0, 0), ('taxes.madi', 0, 0)])
    s.tell('exit', None)
    same('exit without shutdown', s.process.wait(10), 1)


with tempfile.TemporaryDirectory() as folder:
    # A space, since that's written in another way in addresses
    folder = os.path.realpath(folder) + '/a b'
    os.mkdir(folder)
    test(folder)

print('Server: all passed' if failed == 0 else f'{failed} failed')
sys.exit(failed > 0)
