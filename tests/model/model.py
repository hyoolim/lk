#!/usr/bin/env python3
"""Runs random programs, and compares what they print with a small model of Madi that's written here.

The model says what calls, blocks, variables, return, continue, loops, errors, methods and cases should do, without
looking at how Madi does it. So it still works when the main loop changes, or when it's written in another language.

Usage: model.py path/to/madi path/to/stdlib [seed] [count]
"""
import itertools
import os
import random
import subprocess
import sys
import tempfile
import threading

MAX_STEPS = 4000

# How an error that Madi itself raises is printed. The words in it may change
OTHER = 'an error'


class TooLong(Exception):
    pass


def check_size(*numbers):
    # A call in a call that doubles a number soon has one that's too big for an Integer
    if any(abs(n) >= 2**63 for n in numbers):
        raise TooLong


class MadiError(Exception):
    # Ours are of a type that a catch can ask for
    def __init__(self, message, is_ours=False):
        self.message, self.is_ours = message, is_ours


class Return(Exception):
    def __init__(self, scope, value):
        self.scope, self.value = scope, value


class Break(Exception):
    def __init__(self, loop):
        self.loop = loop


class Continue(Break):
    pass


# Ends the thread of a call that was cancelled
class Cancelled(BaseException):
    pass


# The same for one that still has a finally to run
class Stopped(BaseException):
    pass


class Scope:
    def __init__(self, parent, this, is_named):
        self.names, self.parent, self.this, self.is_named, self.rescue = {}, parent, this, is_named, None
        self.block, self.is_over = None, False

        # What catch and finally got. The kind is Ours or None, for all errors
        self.catches, self.finals, self.is_finishing, self.is_stopped = {}, [], False, False

        # Runs because something else ended
        self.is_final = False

        # The one that this runs a rescue for
        self.rescues = None

        # If it's the block of a loop, which one
        self.loop = None

    def find(self, name):
        while self is not None and name not in self.names:
            self = self.parent
        return self


class Function:
    def __init__(self, block, scope, is_named=False):
        self.cases, self.scope, self.is_named, self.loop = [block], scope, is_named, None


# A call that was started with ~. Each one has a thread, but only one of them ever goes on at a time
class Call:
    def __init__(self, owner):
        self.owner, self.state, self.value, self.on = owner, 'waits', None, None
        self.turn, self.scopes = threading.Semaphore(0), []

        # It waits for something that can never happen, like two that wait for each other
        self.is_stuck = False

        # Goes on with the finally of this call after it was cancelled. Its own error is the value then
        self.left, self.is_cleaning, self.must_stop = None, False, False


class Thing:
    def __init__(self, methods, scope, fields):
        self.methods, self.scope, self.fields = methods, scope, fields


# An argument that takes a list apart, like [x1, x2, l3...]
class Pattern:
    def __init__(self, names, rest):
        self.names, self.rest = names, rest

    def fits(self, v):
        return isinstance(v, list) and (len(v) == len(self.names) or bool(self.rest) and len(v) > len(self.names))

    def code(self):
        return '[' + ', '.join(self.names + ([self.rest + '...'] if self.rest else [])) + ']'


class Block:
    # The result is the type after ->, or None for anything
    def __init__(self, params, rest, body, last, result=None):
        self.params, self.rest, self.body, self.last, self.result = params, rest, body, last, result
        self.kind = None

        # What some of the arguments are if they're left out, by their name. They're next to each other
        self.defaults = {}

    # With defaults it's the same as a case for each number of arguments. The others are defined first in there
    def cases(self):
        names = list(self.defaults)
        found = []

        for count in range(len(names), -1, -1):
            out = names[count:]
            body = [('define', n, self.defaults[n]) for n in out] + self.body
            found.append(Block([p for p in self.params if p not in out], self.rest if count == len(names) else None, body, self.last, self.result))

            if self.rest and count < len(names):
                body.insert(len(out), ('define', self.rest, ('items', [])))

        return found

    def gives(self, v):
        if self.result is None or v is None and self.result.endswith('?'):
            return True
        kinds = {'Number': int, 'String': str, 'List': list}
        return isinstance(v, kinds[self.result.rstrip('?')]) and not isinstance(v, bool)

    def fits(self, args):
        if len(args) != len(self.params) and not (self.rest and len(args) > len(self.params)):
            return False
        return all(
            p.fits(a) if isinstance(p, Pattern) else isinstance(p, str) or type(p) is type(a) and p == a
            for p, a in zip(self.params, args)
        )

    # Without a rest a pattern says more, and otherwise the one with more names
    def worth(self):
        return [
            (1, not p.rest, len(p.names)) if isinstance(p, Pattern) else (0,) if isinstance(p, str) else (1,)
            for p in self.params
        ]


def text(v):
    if v is None:
        return 'Nil'
    if isinstance(v, bool):
        return 'True' if v else 'False'
    if isinstance(v, str):
        return "'" + v + "'"
    if isinstance(v, list):
        return '[' + ', '.join(map(text, v)) + ']'
    return str(v)


# What the expressions do. Each is a tuple with its kind first
class Machine:
    is_strict = True  # && and || only take True and False. In old recordings they take anything

    def __init__(self):
        self.steps, self.said = 0, []

        # All that aren't done, the ones that can go on, and the ones that sleep. Sleeping takes no time here, so
        # whoever sleeps first wakes up first
        self.now = Call(None)
        self.calls, self.ready, self.asleep, self.switches = [self.now], [], [], 0

    # Calls that were started

    # Lets the next one go on, and comes back when it's this one's turn again
    def switch(self):
        me = self.now
        self.wake_next()
        self.take_turn(me)

    def wake_next(self):
        if not self.ready and not self.asleep:
            self.calls[0].is_stuck = True
            self.ready.append(self.calls[0])
        if not self.ready:
            sleeper = self.asleep.pop(0)
            sleeper.on = None
            self.ready.append(sleeper)
        self.ready.pop(0).turn.release()

    def take_turn(self, me):
        me.turn.acquire()
        while me.left:
            me = me.left
        if me.state == 'cancelled':
            raise Cancelled
        self.now, me.on = me, None
        self.switches += 1
        if me.must_stop:
            me.must_stop = False
            raise Stopped
        if me.is_stuck:
            me.is_stuck = False
            raise MadiError(OTHER)
        if isinstance(self.stop, BaseException):
            raise self.stop

    # For a mistake that ends everything, like a program that takes too long
    stop = None

    def do_nap(self, s):
        self.asleep.append(self.now)
        self.switch()

    def do_start(self, s, name, args):
        function, args = s.find(name).names[name], self.values(self.args(args, s))
        owner = s

        while not owner.is_named:
            owner = owner.parent

        call, caller = Call(None if owner.is_over else owner), self.now

        def go():
            try:
                self.take_turn(call)
                try:
                    end = 'done', self.call_word(function, args, name)
                except MadiError as error:
                    end = 'failed', error
                except Stopped:
                    end = ('failed', self.now.value) if self.now.value else ('cancelled', None)
                self.settle(self.now, *end)
                self.wake_next()
            except Cancelled:
                pass
            except BaseException as error:
                self.stop = error
                self.calls[0].turn.release()

        self.calls.append(call)
        self.ready.insert(0, caller)
        threading.Thread(target=go, daemon=True).start()
        call.turn.release()
        self.take_turn(caller)
        return call

    # An error stays until someone sees it
    def settle(self, call, state, value):
        call.state, call.value = state, value

        if state != 'failed':
            self.calls.remove(call)

        self.ready.extend(c for c in self.calls if c.on is call and c.state == 'waits')

    # What a call gives, after waiting for it
    def finished(self, v):
        if not isinstance(v, Call):
            return v

        if v is self.now:
            raise MadiError(OTHER)
        if v.state == 'waits':
            self.now.on = v
            self.switch()

        if v.state == 'cancelled':
            raise MadiError(OTHER)
        if v.state == 'failed':
            if v in self.calls:
                self.calls.remove(v)
            raise v.value
        return v.value

    def values(self, items):
        return [self.finished(v) for v in items]

    # Before a function ends
    def wait_for_started(self, scope):
        while True:
            mine = [c for c in self.calls if c.owner is scope]

            for c in mine:
                if c.state == 'failed':
                    self.calls.remove(c)
                    raise c.value

            if not mine:
                return

            self.now.on = mine[0]
            self.switch()

    def cancel_started(self, scope):
        # What a rescue starts belongs to the function
        if scope.rescues:
            self.cancel_started(scope.rescues)

        while True:
            c = next((c for c in self.calls if c.owner is scope and not (c.is_cleaning and c.state == 'waits')), None)

            if c is None:
                return
            if c.state == 'failed':
                self.calls.remove(c)
                continue
            if self.has_finally(c):
                self.start_cleaning(c)
                continue
            if c in self.asleep:
                self.asleep.remove(c)
            if c in self.ready:
                self.ready.remove(c)

            self.settle(c, 'cancelled', None)
            c.turn.release()

            for inside in reversed(c.scopes):
                self.cancel_started(inside)

    def has_finally(self, call):
        return any(
            s.finals or s.is_finishing or any(self.has_finally(c) for c in self.calls if c.owner is s) for s in call.scopes)

    # For everyone else it's over, but another one goes on in its thread
    def start_cleaning(self, call):
        left = Call(call.owner)
        left.turn, left.scopes, left.is_cleaning = call.turn, call.scopes, True
        call.left = left
        self.calls.append(left)
        finishing = [s for s in call.scopes if s.is_finishing]

        if finishing:
            finishing[-1].is_stopped = True
            left.on = call.on
            self.asleep = [left if c is call else c for c in self.asleep]
            self.ready = [left if c is call else c for c in self.ready]
        else:
            left.must_stop = True
            self.asleep = [c for c in self.asleep if c is not call]
            self.ready = [left] + [c for c in self.ready if c is not call]

        self.settle(call, 'cancelled', None)

    # Everything else

    def call(self, function, args, name, this=None, rescues=None, is_final=False):
        found = [c for c in function.cases if c.fits(args)]

        if not found:
            raise MadiError(OTHER)

        # A value is closer than any argument, and then the last one wins
        best = found[0]

        for case in found[1:]:
            if (not case.rest, case.worth()) >= (not best.rest, best.worth()):
                best = case

        scope = Scope(function.scope, function.scope.this if this is None else this, function.is_named)
        scope.rescues = rescues
        scope.loop = function.loop
        scope.is_final = is_final

        for p, a in zip(best.params, args):
            if isinstance(p, str):
                scope.names[p] = a

            if isinstance(p, Pattern):
                scope.names.update(zip(p.names, a))

                if p.rest:
                    scope.names[p.rest] = a[len(p.names):]

        if best.rest:
            scope.names[best.rest] = list(args[len(best.params):])

        return self.run(best, scope)

    # A function without arguments can stand in for a list, so what it gives gets the arguments
    def call_word(self, function, args, name, this=None):
        case = function.cases[0]

        if args and len(function.cases) == 1 and not case.params and not case.rest and not any(isinstance(a, Function) for a in args):
            given = self.call(function, [], name, this)

            if isinstance(given, list) and len(args) == 1 and args[0] is not None:
                return given[args[0]] if args[0] < len(given) else None
            raise MadiError(OTHER)

        return self.call(function, args, name, this)

    def run(self, block, scope):
        scope.block = block
        inside = self.now.scopes
        inside.append(scope)

        try:
            return self.run_to_end(block, scope)
        finally:
            scope.is_over = True
            inside.remove(scope)

    # Both ways to end wait for what it started, and that can still raise an error
    def run_to_result(self, block, scope):
        try:
            value = self.run_body(block, scope)
        except Return as result:
            if result.scope is not scope:
                raise
            self.wait_for_started(scope)
            return result.value

        self.wait_for_started(scope)

        if scope.rescues:
            self.wait_for_started(scope.rescues)

        return self.held_to(block, value)

    def run_to_end(self, block, scope):
        value = ended = None

        try:
            value = self.run_to_result(block, scope)
        except MadiError as error:
            ended = self.finish_calls(scope, error)
            caught = ended is error and self.find_catch(scope, error)

            if caught:
                ended = None
                rescue = caught.cases[0]

                # What it gives is what the function gives, so it's held to the same
                rescue = Block(rescue.params, rescue.rest, rescue.body, rescue.last, rescue.result or block.result)

                # What it starts belongs to the function
                try:
                    value = self.call(Function(rescue, caught.scope), [error], 'rescue', rescues=scope)
                except Return as result:
                    if result.scope is scope:
                        try:
                            self.wait_for_started(scope)
                            value = result.value
                        except MadiError as e:
                            ended = e
                    else:
                        ended = result
                except (MadiError, Break, Stopped) as e:
                    ended = e
        except (Return, Break, Stopped) as e:
            ended = e

        # Leaving only waits for what was started if there's something to do after that
        if scope.finals or not isinstance(ended, (Return, Break)):
            ended = self.run_finals(scope, ended)

        if ended:
            raise ended
        return value

    def find_catch(self, scope, error):
        return error.is_ours and scope.catches.get('Ours') or scope.catches.get(None) or scope.rescue

    # An error cancels what the function started, and waits until that has cleaned up
    def finish_calls(self, scope, ended):
        self.cancel_started(scope)

        while True:
            try:
                self.wait_for_started(scope)
                return ended
            except (MadiError, Stopped) as e:
                self.cancel_started(scope)
                ended = self.first_of(ended, e)

    # Which one goes on. The first error is the one that says what's wrong, and nothing stops a cancel
    def first_of(self, ended, e):
        if isinstance(ended, Stopped):
            if isinstance(e, MadiError) and not self.now.value:
                self.now.value = e
            return ended
        return ended if isinstance(ended, MadiError) and isinstance(e, MadiError) else e

    # Runs what finally got, the last one first. Returns what goes on outside, or None
    def run_finals(self, scope, ended):
        if isinstance(ended, (MadiError, Stopped)):
            ended = self.finish_calls(scope, ended)

        while True:
            try:
                self.wait_for_started(scope)

                if scope.rescues:
                    self.wait_for_started(scope.rescues)
                if not scope.finals:
                    return ended

                final = scope.finals.pop()
                scope.is_finishing = True
                self.call(final, [], 'finally', is_final=True)
            except (MadiError, Stopped) as e:
                self.cancel_started(scope)
                ended = self.first_of(ended, e)
            finally:
                scope.is_finishing = False

                if scope.is_stopped:
                    scope.is_stopped = False
                    ended = Stopped()

    def run_body(self, block, scope):
        for statement in block.body:
            self.do(statement, scope)

        return self.do(block.last, scope)

    def held_to(self, block, value):
        if not block.gives(value):
            raise MadiError(OTHER)
        return value

    def args(self, items, scope):
        out = []
        for kind, item in items:
            value = self.do(item, scope)
            out.extend(value) if kind == 'spread' else out.append(value)
        return out

    def do(self, e, s):
        self.steps += 1

        if self.steps > MAX_STEPS:
            raise TooLong

        return getattr(self, 'do_' + e[0])(s, *e[1:])

    def do_value(self, s, v):
        return v

    def do_items(self, s, items):
        return self.args(items, s)

    def do_get(self, s, name):
        found = s.find(name)

        if found is None:
            raise MadiError(OTHER)

        return self.finished(found.names[name])

    # Without waiting for it
    def value_of(self, v):
        return v.value if isinstance(v, Call) and v.state == 'done' else v

    def do_define(self, s, name, e, hides=False):
        value = self.do(e, s)

        if name in s.names:
            raise MadiError(OTHER)

        s.names[name] = value
        return value

    # [a, b, more...] := list, where nothing is there if it doesn't fit
    def do_take(self, s, names, rest, e):
        value = self.finished(self.do(e, s))

        if not Pattern(names, rest).fits(value) or any(n in s.names for n in [*names, rest]):
            raise MadiError(OTHER)

        s.names.update(zip(names, value))

        if rest:
            s.names[rest] = value[len(names):]

        return value

    def do_set(self, s, name, e):
        value = self.do(e, s)
        s.find(name).names[name] = value
        return value

    def do_add(self, s, name, e):
        found = s.find(name)
        switches = self.switches
        before = self.finished(found.names[name])
        value = self.finished(self.do(e, s))
        value = self.number(before) + self.number(value)
        check_size(value)

        if self.switches != switches and self.value_of(found.names[name]) != before:
            raise MadiError(OTHER)

        found.names[name] = value
        return value

    def number(self, v):
        if v is None:
            raise MadiError(OTHER)
        return v

    def do_sum(self, s, sign, a, b):
        a, b = self.do(a, s), self.do(b, s)
        a, b = self.finished(a), self.finished(b)

        if sign == '==':
            return a == b

        self.number(a)
        self.number(b)
        check_size(a + b, a - b, a * b)
        return {'+': lambda: a + b, '-': lambda: a - b, '*': lambda: a * b % 97, '<': lambda: a < b}[sign]()

    # The right side only runs if it's needed, except with a * at the end
    def do_logic(self, s, sign, a, b):
        a = self.do(a, s)

        if sign[-1] == '*':
            b = self.do(b, s)
            a, b = self.finished(a), self.finished(b)
        else:
            a = self.finished(a)

        if sign.startswith('??'):
            needs_right = a is None
        elif self.is_strict and not isinstance(a, bool):
            raise MadiError(OTHER)
        else:
            needs_right = (a not in (None, False, 0, '', [])) == sign.startswith('&&')

        if needs_right:
            b = b if sign[-1] == '*' else self.do(b, s)

            if self.is_strict and not sign.startswith('??'):
                b = self.finished(b)

                if not isinstance(b, bool):
                    raise MadiError(OTHER)

            return b

        return False if sign.startswith('&&') else a

    def do_choose(self, s, test, yes, no):
        block = yes if self.do(test, s) else no

        if block is None:
            return None

        return self.call(Function(block, s), [], 'side')

    def do_function(self, s, name, cases):
        function = Function(cases[0], s, True)
        function.cases = [c for case in cases for c in case.cases()]
        s.names[name] = function
        return function

    def do_call(self, s, name, args):
        return self.call_word(s.find(name).names[name], self.values(self.args(args, s)), name)

    def do_call_value(self, s, block, args):
        return self.call(Function(block, s), self.values(self.args(args, s)), 'the function')

    def do_with_name(self, s, name, args, other):
        args = self.values(self.args(args, s)) + [s.find(other).names[other]]
        return self.call(s.find(name).names[name], args, name)

    def do_with_block(self, s, name, args, block):
        args = self.values(self.args(args, s)) + [Function(block, s)]
        return self.call(s.find(name).names[name], args, name)

    def do_text(self, s, parts):
        return ''.join(e if isinstance(e, str) else text(self.do(e, s)) for e in parts)

    def do_say(self, s, e):
        value = self.finished(self.do(e, s))
        self.said.append(text(value))
        return value

    # Calls the block for each of the arguments, until a break in there
    def go_around(self, s, block, many, name):
        function = Function(block, s)
        function.loop = object()

        try:
            for args in many:
                try:
                    self.call(function, args, name)
                except Continue as e:
                    if e.loop is not function.loop:
                        raise
        except Break as e:
            if e.loop is not function.loop:
                raise

    def do_each(self, s, e, block):
        self.go_around(s, block, ([v] for v in self.do(e, s)), 'each')

    def do_map(self, s, e, block):
        return [self.call(Function(block, s), [v], 'map') for v in self.do(e, s)]

    def do_while(self, s, name, block):
        def turns():
            while s.find(name).names[name] > 0:
                yield []

        self.go_around(s, block, turns(), 'while')

    def do_loop(self, s, block):
        self.go_around(s, block, itertools.repeat([]), 'loop')

    # It belongs to the loop that it's written in, and can't leave a function with a name
    def do_break(self, s, kind=Break):
        at = s

        while not at.loop and not at.is_named and at.parent:
            at = at.parent

        if not at.loop or at not in self.now.scopes:
            raise MadiError(OTHER)

        self.check_leaves(at)

        raise kind(at.loop)

    def do_continue(self, s):
        self.do_break(s, Continue)

    def do_return(self, s, e):
        value = None if e is None else self.do(e, s)
        home = s

        while not home.is_named:
            home = home.parent

        value = self.held_to(home.block, value)

        # A call can't end the function that started it
        if home not in self.now.scopes:
            raise MadiError(OTHER)

        self.check_leaves(home)
        raise Return(home, value)

    # A finally can't do that, since something else has ended already
    def check_leaves(self, home):
        scopes = self.now.scopes

        if any(s.is_final for s in scopes[scopes.index(home) + 1:]):
            raise MadiError(OTHER)

    def do_raise(self, s, e, is_ours=False):
        raise MadiError(self.do(e, s), is_ours)

    def do_catch(self, s, block):
        s.catches[block.kind] = Function(block, s)

    def do_finally(self, s, block):
        s.finals.append(Function(block, s))

    def do_try(self, s, block, catches, final):
        scope = Scope(None, None, True)
        scope.catches = {b.kind: Function(b, s) for b in catches}
        scope.finals = [Function(final, s)] if final else []
        return self.run(Block([], None, [], ('try_block', Function(block, s))), scope)

    def do_try_block(self, s, function):
        return self.call(function, [], 'try')

    def do_rescue(self, s, block):
        s.rescue = Function(block, s)

    def do_message(self, s, name):
        return s.find(name).names[name].message

    def do_thing(self, s, name, fields, methods):
        s.names[name] = Thing({n: Function(b, s, True) for n, b in methods}, s, fields)

    def do_new(self, s, name, args):
        args, thing = self.args(args, s), s.find(name).names[name]
        return Thing(thing.methods, thing.scope, dict(zip(thing.fields, args)))

    def do_send(self, s, e, name, args):
        thing = self.do(e, s)
        return self.call_word(thing.methods[name], self.args(args, s), name, thing)

    def do_field(self, s, e, name):
        return self.do(e, s).fields[name]

    def do_add_field(self, s, e, name, n):
        thing = self.do(e, s)
        thing.fields[name] = self.number(thing.fields[name]) + self.do(n, s)
        return thing.fields[name]

    def do_self(self, s):
        return s.this

    def do_push(self, s, name, e):
        items = s.find(name).names[name]
        items.append(self.do(e, s))

    def do_missing(self, s, e):
        self.do(e, s)
        raise MadiError(OTHER)

    def do_maker(self, s, name, start, step):
        inside = Scope(s, s.this, True)
        inside.names['n'] = self.do(start, s)
        s.names[name] = Function(Block([], None, [], ('add', 'n', ('value', step))), inside)


# The same as Madi code
class Writer:
    def block(self, b, depth):
        pad = '    ' * depth
        params = [
            f'{p} := {self.code(b.defaults[p], depth)}' if isinstance(p, str) and p in b.defaults else p if isinstance(p, str) else p.code() if isinstance(p, Pattern) else f'v{i} : {text(p)}'
            for i, p in enumerate(b.params)
        ]

        if b.kind:
            params[0] += ' : ' + b.kind
        if b.rest:
            params.append(b.rest + '...')

        lines = [pad + '    ' + self.code(e, depth + 1) for e in b.body + [b.last]]
        result = f' -> {b.result}' if b.result else ''
        return '{ ' + ', '.join(params) + result + ' |\n' + '\n'.join(lines) + '\n' + pad + '}'

    def args(self, items, depth):
        return ', '.join(('*' if kind == 'spread' else '') + self.code(e, depth) for kind, e in items)

    # Leaves out all parentheses that aren't needed
    def logic(self, e, d):
        def tightness(e):
            if e[0] == 'sum':
                return 3
            if e[0] == 'logic':
                return 2 if e[1] == '&&' else 1
            return 4

        sides = []

        for is_right, side in enumerate(e[2:]):
            if side[0] == 'logic' and tightness(side) >= tightness(e) + is_right:
                sides.append(self.logic(side, d))
            else:
                code = self.code(side, d)
                sides.append(code[1:-1] if side[0] == 'sum' else code)

        return f'{sides[0]} {self.sign(e[1])} {sides[1]}'

    def sign(self, sign):
        return sign

    # A method of a whole expression
    def after(self, e, call):
        return f'({e}).{call}'

    def code(self, e, d):
        kind, *r = e

        if kind == 'value':
            return text(r[0])
        if kind == 'text':
            parts = [e.replace('{', '\\{') if isinstance(e, str) else '{' + self.code(e, d) + '}' for e in r[0]]
            return '"' + ''.join(parts) + '"'
        if kind == 'items':
            return '[' + self.args(r[0], d) + ']'
        if kind == 'get':
            return r[0]
        if kind == 'define':
            return f'{r[0]} {self.sign(":=*" if r[2:] == [True] else ":=")} {self.code(r[1], d)}'
        if kind == 'take':
            return f'{Pattern(r[0], r[1]).code()} := {self.code(r[2], d)}'
        if kind == 'set':
            return f'{r[0]} = {self.code(r[1], d)}'
        if kind == 'add':
            return f'({r[0]} += {self.code(r[1], d)})'
        if kind == 'sum':
            a, b = self.code(r[1], d), self.code(r[2], d)
            return f'(({a} * {b}) % 97)' if r[0] == '*' else f'({a} {r[0]} {b})'
        if kind == 'logic':
            return f'({self.logic(e, d)})'
        if kind == 'choose':
            test, yes = self.code(r[0], d), self.block(r[1], d)

            # Both ways to write it mean the same. Which one is used only has to be the same every time,
            # also when the text in it is written for an old recording
            if yes.count('\n') % 2:
                no = '' if r[2] is None else ' ! ' + self.block(r[2], d)
                return f'({test} ? {yes}{no})'

            if r[2] is None:
                return f'if ({test}) {yes}'

            # Another choice that's alone in the block can follow without one
            other = r[2].last if not r[2].body and r[2].last[0] == 'choose' else None
            no = self.code(other, d) if other else ''
            return f'if ({test}) {yes} else ' + (no if no.startswith('if ') else self.block(r[2], d))
        if kind == 'function':
            lines = [f'{r[0]} := {self.block(r[1][0], d)}'] + [f'{r[0]} += {self.block(b, d)}' for b in r[1][1:]]
            return ('\n' + '    ' * d).join(lines)
        if kind == 'call':
            return f'{r[0]}({self.args(r[1], d)})'
        if kind == 'with_block':
            args = f'({self.args(r[1], d)})' if r[1] else ''
            return f'{r[0]}{args} {self.block(r[2], d)}'
        if kind == 'say':
            return f'say({self.code(r[0], d)})'
        if kind == 'call_value':
            return f'{self.block(r[0], d)}({self.args(r[1], d)})'
        if kind == 'with_name':
            return f'{r[0]}({self.args(r[1] + [("one", ("get", "@" + r[2]))], d)})'
        if kind == 'map' and r[1].body:
            return '(' + self.after(f'{self.code(r[0], d)} ++ []', f'map {self.block(r[1], d)}') + ')'
        if kind in ('each', 'map'):
            return f'{self.code(r[0], d)}.{kind} {self.block(r[1], d)}'
        if kind == 'while':
            return f'while({r[0]} > 0) {self.block(r[1], d)}'
        if kind == 'loop':
            return f'loop {self.block(r[0], d)}'
        if kind == 'return' and r[0] is None:
            return 'return'
        if kind == 'raise' and r[1:] == [True]:
            return f'throw(Ours.new({self.code(r[0], d)}))'
        if kind in ('return', 'raise'):
            return f'{"throw" if kind == "raise" else kind}({self.code(r[0], d)})'
        if kind in ('catch', 'finally'):
            return f'{kind} {self.block(r[0], d)}'
        if kind == 'try':
            words = [('catch', b) for b in r[1]] + ([('finally', r[2])] if r[2] else [])
            return f'try {self.block(r[0], d)}' + ''.join(f' {word} {self.block(b, d)}' for word, b in words)
        if kind == 'rescue':
            return f'catch {self.block(r[0], d)}'
        if kind == 'message':
            return f'about({r[0]})'
        if kind == 'thing':
            pad = '    ' * (d + 1)
            methods = [f'{pad}{n} := {self.block(b, d + 1)}' for n, b in r[2]]
            fields = ''.join(f'{pad}{f} : Object?\n' for f in r[1])
            given, filled = ', '.join(r[1]), '; '.join(f'{f} = {f}' for f in r[1])
            new = f'{pad}.new := {{ {given} | SELF {{ {filled} }} }}\n'
            return f'{r[0]} := type {{\n{fields}{new}' + '\n'.join(methods) + '\n' + '    ' * d + '}'
        if kind == 'new':
            return f'{r[0]}.new({self.args(r[1], d)})'
        if kind == 'send':
            return f'{self.code(r[0], d)}.{r[1]}({self.args(r[2], d)})'
        if kind == 'field':
            return f'{self.code(r[0], d)}.{r[1]}'
        if kind == 'add_field':
            return f'({self.code(r[0], d)}.{r[1]} += {self.code(r[2], d)})'
        if kind == 'self':
            return 'SELF'
        if kind == 'push':
            return f'{r[0]}.push!({self.code(r[1], d)})'
        if kind == 'missing':
            return f'{self.code(r[0], d)}.zork'
        if kind == 'start':
            return f'~{r[0]}({self.args(r[1], d)})'
        if kind == 'nap':
            return 'nap()'
        if kind == 'maker':
            return f'make_{r[0]} := {{ n | {{ | n += {r[2]} }} }}\n{"    " * d}{r[0]} := make_{r[0]}({self.code(r[1], d)})'
        return kind


# What can be used at this place in the program
class Place:
    def __init__(self, up=None):
        self.up, self.here = up, set()
        self.numbers, self.lists, self.functions, self.things, self.takers = ([*getattr(up, k)] if up else [] for k in
            ('numbers', 'lists', 'functions', 'things', 'takers'))
        self.fields = up.fields if up else []
        self.is_named = self.is_block = False

        # Inside of a loop, if nothing with a name is in between
        self.can_break = False
        self.frozen = set(up.frozen) if up else set()


class Maker:
    # For recordings from before there were result types, @hello and calls of blocks
    is_old = False
    numbers_in_logic = 0.1  # They're an error, except in old recordings, where 0 counts as false

    # Whether calls can start with ~
    can_start = False

    # Whether there can be a try, a finally, and a catch for some errors
    can_try = False

    def __init__(self, r):
        self.r, self.count = r, 0

    def name(self, start, place, known):
        # Sometimes one that hides another one outside
        hidden = [n for n in known if n not in place.here and n not in place.frozen and n.startswith(start)]

        if hidden and self.r.random() < 0.3:
            name = self.r.choice(hidden)
        else:
            self.count += 1
            name = start + str(self.count)

        place.here.add(name)
        return name

    def hides(self, p, name):
        hides = False

        while (p.is_block or not p.is_named) and p.up and not hides:
            p = p.up
            hides = name in p.here

        return hides

    # A block can only hide a name of the function that it's in with :=*, as in old recordings
    def define(self, start, p, known, e):
        name = self.name(start, p, known)
        known.append(name)
        hides = self.hides(p, name)
        return ('define', name, e, True) if hides else ('define', name, e)

    def number(self, p, d):
        r = self.r

        if d > 0 and r.random() < 0.06:
            signs = ('||', '??') if r.random() < self.numbers_in_logic else ('??',)
            return ('logic', self.sign(signs), self.number(p, d - 1), self.number(p, d - 1))

        k = r.randrange(18) if d > 0 else r.randrange(4)

        if k < 2 or k < 5 and not p.numbers:
            return ('value', r.randrange(10))
        if k < 5:
            return ('get', r.choice(p.numbers))
        if k < 8 and not (k == 6 and self.can_start):
            return ('sum', r.choice('+-*'), self.number(p, d - 1), self.number(p, d - 1))
        if self.can_start and k in (6, 8) and r.random() < 0.3:
            e = self.start(p, d - 1)
            if e:
                return ('say', e) if k == 8 else ('sum', '+', e, self.number(p, d - 1))
        if k == 8:
            return ('say', self.number(p, d - 1))
        if k == 9:
            return ('choose', self.test(p, d - 1), self.block(p, d - 1), self.block(p, d - 1))
        if k in (10, 11) and p.functions:
            return self.call(p, d - 1)
        if k == 12 and p.fields:
            return ('field', ('self',), r.choice(p.fields))
        if k == 13 and p.things:
            name, fields, methods = r.choice(p.things)
            e = ('new', name, self.args(p, d - 1, len(fields)))
            if methods and r.random() < 0.8:
                method, size = r.choice(methods)
                return ('send', e, method, self.args(p, d - 1, size))
            return ('field', e, r.choice(fields))
        if self.can_try and d > 0 and r.random() < 0.02:
            return self.trial(p, d - 1)
        if self.can_try and k == 14 and r.random() < 0.1:
            return ('raise', ('value', 'e' + str(r.randrange(9))), True)
        if k == 14 and r.random() < 0.25:
            return r.choice((('return', None) if self.is_old else ('continue',), ('return', self.number(p, d - 1)), ('return', None), ('raise', ('value', 'e' + str(r.randrange(9)))),
                ('missing', self.number(p, d - 1))))
        free = [n for n in p.numbers if n not in p.frozen]
        if k == 15 and free:
            return ('add', r.choice(free), ('value', r.randrange(1, 5)))
        if k == 16 and p.takers:
            return ('call', r.choice(p.takers), [('one', self.list(p, d - 1))])
        if k == 17 and not self.is_old:
            size = r.randrange(3)
            b = self.block(p, d - 1, ['number'] * size)
            return ('call_value', b, self.args(p, d - 1, size))
        return self.number(p, d - 1)

    def text(self, p, d):
        parts = [self.r.choice(('a', '{', '}', ', ', '{}')) if self.r.random() < 0.5 else self.number(p, d) for _ in range(4)]
        return ('text', parts)

    # Old recordings always ran both sides
    def sign(self, signs):
        return self.r.choice(signs) + ('*' if self.is_old or self.r.random() < 0.1 else '')

    def test(self, p, d):
        if d > 0 and self.r.random() < 0.4:
            sign = self.sign(('&&', '||'))
            left = self.number if sign[0] == '&' and self.r.random() < 0.2 * self.numbers_in_logic else self.test
            return ('logic', sign, left(p, d - 1), self.test(p, d - 1))

        return ('sum', self.r.choice(('<', '==')), self.number(p, d), self.number(p, d))

    def args(self, p, d, size):
        r = self.r
        if size > 1 and r.random() < 0.2:
            at = r.randrange(size)
            many = ('items', [('one', self.number(p, d)) for _ in range(size - at)])
            return [('one', self.number(p, d)) for _ in range(at)] + [('spread', many)]
        return [('one', self.number(p, d)) for _ in range(size)]

    def call(self, p, d):
        name, sizes, takes_block = self.r.choice(p.functions)
        size = self.r.choice(sizes)

        # Not enough or too many arguments, once in a while
        if self.r.random() < 0.02:
            size += 1

        plain = [f[0] for f in p.functions if not f[2] and f[0] != name and 1 in f[1]]

        if takes_block and plain and not self.is_old and self.r.random() < 0.3:
            return ('with_name', name, self.args(p, d, size), self.r.choice(plain))
        if takes_block:
            return ('with_block', name, self.args(p, d, size), self.block(p, d, ['number']))
        return ('call', name, self.args(p, d, size))

    def list(self, p, d):
        r, k = self.r, self.r.randrange(4)
        if k == 0 and p.lists:
            return ('get', r.choice(p.lists))
        if k == 1 and d > 0:
            return ('map', self.list(p, d - 1), self.block(p, d - 1, ['number']))
        items = [('one', self.number(p, d - 1)) for _ in range(r.randrange(5))]
        if p.lists and r.random() < 0.3:
            items.insert(r.randrange(len(items) + 1), ('spread', ('get', r.choice(p.lists))))
        return ('items', items)

    def block(self, up, d, params=(), size=None, inside=None, is_named=False, rest=False, values=(), is_loop=False):
        p = Place(up)
        p.is_named = is_named
        p.can_break = not is_named and (is_loop or up is not None and up.can_break)

        if inside:
            inside(p)

        names = []
        for i, _ in enumerate(params):
            if i < len(values) and values[i] is not None:
                names.append(values[i])
                continue
            name = self.name('x', p, p.numbers)
            names.append(name)
            p.numbers.append(name)

        more = None
        if rest:
            more = self.name('l', p, p.lists)
            p.lists.append(more)

        body = []
        if self.can_try:
            if self.r.random() < 0.15:
                body.extend(('catch', b) for b in self.catches(p, d))
        elif self.r.random() < 0.12:
            body.append(('rescue', self.rescue(p, d)))
        for _ in range(self.r.randrange(3) if size is None else size):
            body.extend(self.statement(p, d))
        last = self.number(p, d) if self.r.random() < 0.95 else self.r.choice((('continue',) if p.can_break and not self.is_old else ('return', None), ('return', None)))
        result = self.r.choice(('Number', 'Number', 'Number?', 'Number?', 'String', 'List')) if is_named and not self.is_old and self.r.random() < 0.3 else None
        return Block(names, more, body, last, result)

    # Gives some arguments a default, which can use the ones before it
    def add_defaults(self, b, up, d, count):
        if self.is_old or not count or self.r.random() > 0.35:
            return [count]

        p, least = Place(up), self.r.randrange(count)
        names = b.params[:count]
        p.here, p.is_named = {*b.params, b.rest}, True

        for i, name in enumerate(names):
            if i >= least:
                b.defaults[name] = self.number(p, d)

            p.numbers.append(name)

        return list(range(least, count + 1))

    def rescue(self, p, d):
        # What's in the block below isn't there yet when it runs
        b = self.block(p, d - 1)
        name = 'e' + str(self.count)
        self.count += 1
        b.params = [name]
        if self.r.random() < 0.7:
            b.body.insert(0, ('say', ('message', name)))
        return b

    def catches(self, p, d):
        kinds = self.r.choice(([None], [None], ['Ours'], ['Ours', None], [None, 'Ours']))
        found = [self.rescue(p, d) for _ in kinds]

        for b, kind in zip(found, kinds):
            b.kind = kind

        return found

    def trial(self, p, d):
        catches = self.catches(p, d) if self.r.random() < 0.8 else []
        final = self.block(p, d, (), 1) if not catches or self.r.random() < 0.4 else None
        return ('try', self.block(p, d), catches, final)

    def statement(self, p, d):
        r, k = self.r, self.r.randrange(20)
        free = [n for n in p.numbers if n not in p.frozen]

        if self.can_start and r.random() < 0.3:
            found = self.concurrent(p, d, free)
            if found:
                return found

        if self.can_try and d > 0 and r.random() < 0.06:
            return [('finally', self.block(p, d - 1, (), 1))]

        # Mostly where there's something to leave
        if not self.is_old and r.random() < (0.12 if p.can_break else 0.003):
            way = (r.choice(('break', 'continue')),)
            return [('choose', self.test(p, d - 1), Block([], None, [], way), None) if r.random() < 0.8 else way]
        if not self.is_old and r.random() < 0.05:
            count, rest = r.randrange(1, 4), None
            size = count + (r.random() < 0.3)
            e = self.list(p, d - 1) if r.random() < 0.05 else ('items', [('one', self.number(p, d - 1)) for _ in range(size)])
            names = []

            for _ in range(count):
                names.append(self.name('x', p, [n for n in p.numbers if not self.hides(p, n)]))

            if size > count or r.random() < 0.3:
                rest = self.name('l', p, [n for n in p.lists if not self.hides(p, n)])
                p.lists.append(rest)

            p.numbers += names
            return [('take', names, rest, e)]
        if k < 3:
            e = self.number(p, d)
            return [self.define('x', p, p.numbers, e)]
        if k < 5 and free:
            return [('set', r.choice(free), self.number(p, d))]
        if k < 7 or d <= 0:
            return [('say', self.number(p, d))]
        if k == 7:
            e = self.list(p, d - 1)
            return [self.define('l', p, p.lists, e)]
        if k == 8:
            return [('say', self.list(p, d - 1))]
        if k == 9:
            return [('each', self.list(p, d - 1), self.block(p, d - 1, ['number'], 2, is_loop=True))]
        if k == 10:
            return self.repeat(p, d)
        if k in (11, 12, 13):
            return [self.function(p, d)]
        if k == 14:
            return [self.thing(p, d)]
        if k == 15 and p.lists:
            return [('push', r.choice(p.lists), self.number(p, d - 1))]
        if k == 16:
            self.count += 1
            name = 'c' + str(self.count)
            start = self.number(p, d - 1)
            p.functions.append((name, [0], False))
            return [('maker', name, start, r.randrange(1, 5))]
        if k == 17:
            return [('say', self.text(p, d - 1))]
        if k == 18:
            return [self.taker(p, d)]
        return [('choose', self.test(p, d - 1), self.block(p, d - 1), None)]

    # Starts a call, or lets the others go on
    def concurrent(self, p, d, free):
        r, k = self.r, self.r.randrange(8)

        if k < 2:
            return [('nap',)]
        if k == 2 and free:
            return [('add', r.choice(free), self.number(p, d - 1))]

        e = self.start(p, d - 1)

        if e is None:
            return None
        if k < 5:
            return [self.define('x', p, p.numbers, e)]
        if k == 5 and free:
            return [('set', r.choice(free), e)]
        return [e]

    def start(self, p, d):
        plain = [f for f in p.functions if not f[2]]

        if not plain:
            return None

        name, sizes, _ = self.r.choice(plain)
        return ('start', name, self.args(p, d, self.r.choice(sizes)))

    def taker(self, p, d):
        self.count += 1
        name = 't' + str(self.count)
        cases = []

        for _ in range(self.r.randrange(1, 4)):
            b = self.block(p, d - 1, ['number'] * self.r.randrange(4), None, None, True, self.r.random() < 0.4)
            b.params, b.rest = [Pattern(b.params, b.rest)], None
            cases.append(b)

        if self.r.random() < 0.4:
            b = self.block(p, d - 1, (), None, None, True)
            b.params = ['any']
            cases.insert(self.r.randrange(len(cases) + 1), b)

        # Two for the same arguments are an error
        seen = {}

        for b in cases:
            seen.setdefault((len(b.params[0].names), bool(b.params[0].rest)) if isinstance(b.params[0], Pattern) else 'any', b)

        p.takers.append(name)
        return ('function', name, list(seen.values()))

    def repeat(self, p, d):
        self.count += 1
        name = 'i' + str(self.count)
        p.numbers.append(name)
        p.frozen.add(name)
        down = ('add', name, ('value', -1))
        start = ('define', name, ('value', self.r.randrange(1, 5)))

        b = self.block(p, d - 1, (), 2, is_loop=True)
        # A rescue here would stop the counting
        b.body = [e for e in b.body if e[0] not in ('rescue', 'catch')]
        b.body.insert(0, down)

        if self.r.random() < 0.5:
            return [start, ('while', name, b)]

        b.body.insert(1, ('choose', ('sum', '<', ('get', name), ('value', 1)), Block([], None, [], ('break',)), None))
        return [start, ('loop', b)]

    def function(self, p, d):
        r = self.r
        self.count += 1
        name = 'f' + str(self.count)
        k = r.randrange(5)

        if k == 0:
            # Calls the block that it gets
            size = r.randrange(3)
            b = self.block(p, d - 1, ['number'] * size, 1, lambda q: q.functions.append(('b', [1], False)), True)
            b.params.append('b')
            b.body.insert(r.randrange(len(b.body) + 1), ('say', ('call', 'b', self.args(p, 0, 1))))
            p.functions.append((name, self.add_defaults(b, p, d - 1, size), True))
            return ('function', name, [b])

        if k == 1:
            # Calls itself
            more = self.block(p, d - 1, ['number'], 1, None, True)
            more.last = ('sum', '+', ('call', name, [('one', ('sum', '-', ('get', more.params[0]), ('value', 1)))]), more.last)
            more.body = [e for e in more.body if e[0] != 'set']
            end = self.block(p, d - 1, ['number'], 0, None, True, False, [0])
            below = ('sum', '<', ('get', more.params[0]), ('value', 0))
            more.body.insert(0, ('choose', below, Block([], None, [], ('raise', ('value', 'below'))), None))
            p.functions.append((name, [1], False))
            return ('function', name, [more, end])

        sizes = r.sample(range(4), r.choice((1, 1, 2)))
        cases = [self.block(p, d - 1, ['number'] * n, None, None, True) for n in sizes]

        if r.random() < 0.2 and sizes[0] > 0:
            cases.append(self.block(p, d - 1, ['number'] * sizes[0], None, None, True, False, [r.randrange(4)]))
        if k == 2:
            n = max(sizes)
            cases = [self.block(p, d - 1, ['number'] * n, None, None, True, True)]
            least = self.add_defaults(cases[0], p, d - 1, n)
            sizes = least + [n + 1, n + 2]
        elif len(cases) == 1:
            sizes = self.add_defaults(cases[0], p, d - 1, sizes[0])
        p.functions.append((name, sizes, False))
        return ('function', name, cases)

    def thing(self, p, d):
        self.count += 1
        name = 'T' + str(self.count)
        fields = ['a', 'b'][:self.r.randrange(1, 3)]
        methods, code = [], []

        for i in range(self.r.randrange(3)):
            size = self.r.randrange(3)

            def inside(q):
                q.fields = fields

            b = self.block(p, d - 1, ['number'] * size, None, inside, True)

            if self.r.random() < 0.5:
                b.body.append(('add_field', ('self',), self.r.choice(fields), ('value', self.r.randrange(1, 5))))
            if methods and self.r.random() < 0.5:
                other, n = self.r.choice(methods)
                b.body.append(('say', ('send', ('self',), other, self.args(p, 0, n))))
            code.append((f'm{i}', b))
            methods.append((f'm{i}', size))
        p.things.append((name, fields, methods))
        return ('thing', name, fields, code)


def make(seed):
    r = random.Random(seed)

    while True:
        maker = Maker(r)
        maker.can_start = r.random() < 0.5
        maker.can_try = r.random() < 0.8
        block = maker.block(None, 4, (), 7, None, True)
        machine = Machine()

        try:
            top = Function(block, Scope(None, None, False), True)
            try:
                machine.said.append('gave ' + text(machine.call(top, [], 'main')))
            except MadiError as error:
                machine.said.append('stopped ' + error.message)
        except (TooLong, RecursionError):
            continue

        # Short ones don't say much
        if len(machine.said) > 3:
            return Writer().block(block, 0), machine.said


START = '''OURS := ['below', 'e0', 'e1', 'e2', 'e3', 'e4', 'e5', 'e6', 'e7', 'e8']
code := { v |
    v.is?(List) ? { '[' ++ v.map { i | code(i) }.join(', ') ++ ']' } ! { v.to_code }
}
say := { v | print(code(v)); v }
Ours := type(Error) { }
about := { e | OURS.contains?(e.message) ? { e.message } ! { 'an error' } }
nap := { | sleep(0) }
run := { main |
    catch { e | print('stopped ', about(e)) }
    given := main()
    print('gave ', code(given))
}
'''


def main():
    madi, lib = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    count = int(sys.argv[4]) if len(sys.argv) > 4 else 400
    sys.setrecursionlimit(10000)
    programs = [make(seed * 1000000 + i) for i in range(count)]
    failed = 0

    with tempfile.TemporaryDirectory() as folder:
        path = os.environ.get('MODEL_OUT') or os.path.join(folder, 'model.madi')

        # Many in one file, since most of the time goes into starting
        for first in range(0, count, 50):
            some = programs[first:first + 50]

            with open(path, 'w') as f:
                f.write(START)
                for i, (code, _) in enumerate(some):
                    f.write(f"print('program {first + i}')\nmain{i} := {code}\nrun(@main{i})\n")

            result = subprocess.run([madi, '-l', lib, path], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=300)
            parts = result.stdout.decode('latin1').split('program ')[1:]
            printed = {int(p.split('\n')[0]): p.split('\n')[1:-1] for p in parts}

            for i, (code, said) in enumerate(some):
                got = printed.get(first + i, ['(did not run)'])

                if got != said:
                    failed += 1

                    if failed <= 3:
                        line = next((n for n, (a, b) in enumerate(zip(got + [None], said + [None])) if a != b), 0)
                        print(f'FAILED: program {first + i} with seed {seed}, line {line + 1} of what it prints')
                        print(f'    expected: {(said + [None])[line]}\n    but got:  {(got + [None])[line]}')
                        print(code)

            if result.returncode:
                print(f'FAILED: exit {result.returncode} in programs {first} to {first + 49}')
                print(result.stderr.decode('latin1')[-1500:])
                failed += 1

    if failed:
        sys.exit(1)

    print(f'Model: {count} programs with seed {seed} did what they should')


if __name__ == '__main__':
    main()
