# Scopes

Running a function makes a scope, which holds its variables. In Madi, tools can keep that scope, look into it, change it and connect it to others. That's for debuggers, tests and languages of your own. Most programs never need it, and make their objects with [`type`](language.md#objects).

- [A scope is an object](#a-scope-is-an-object)
- [How names are found](#how-names-are-found)
- [Mirror](#mirror)
- [Running blocks in other scopes](#running-blocks-in-other-scopes)
- [Freezing](#freezing)
- [Running text as code](#running-text-as-code)
- [Sealed worlds](#sealed-worlds)

## A scope is an object

`SCOPE` is the one that's running. It stays alive for as long as something refers to it:

```madi
words := { | hue := 28; lighter := { hue + 10 }; SCOPE }
w := words()
w.hue = 30
w.lighter           # => 40
w.size := 1         # Adds a variable
w.size              # => 1
```

What's below uses that to say what the words of a block mean. It isn't a way to make objects. A scope has no type, so nothing checks what's in it, and making one takes longer than making a record. For an object, use `type`:

```madi
Counter := type { n : Integer; up! := { | .n += 1 } }
c := Counter { n = 5 }
c.up!
c.n                 # => 6
```

What nobody outside should reach gets a name [that starts with `_`](language.md#private-names).

## How names are found

- A name on its own is looked up in the current scope, then in the ones around the place where the code was written, and last among the built-in names.
- A name after a dot is only looked up in that one scope.
- Your variables win over built-in names, so `read` or `args` can be a variable. Only `SCOPE` and `SELF` are reserved.
- If a name is a function without a case for the given arguments, the search goes on outwards.

## Mirror

`Mirror.of(scope)` shows how a scope is put together, and can change it. These things are kept apart from the scope so that they don't clash with its variables.

```madi
person := { name | greet := { greeting ++ ' ' ++ name }; SCOPE }
english := { | greeting := 'hello'; SCOPE }
spanish := { | greeting := 'hola'; SCOPE }

p := person('Hyoo')
m := Mirror.of(p)
m.names.sort        # => ['greet', 'name']

m.parent = english()
p.greet             # => 'hello Hyoo'
m.parent = spanish()
p.greet             # => 'hola Hyoo'
```

| Method | What it does |
| --- | --- |
| `names` | The names of its variables |
| `get(name)` | A variable, without calling it if it's a function. `Nil` if there's none |
| `set(name, value)` | Changes a variable that exists |
| `define(name, value)` | Adds a variable, like `:=`, when its name is only known while the program runs |
| `parent` | A mirror of the scope where names are looked up next, or `Nil` |
| `parent = scope` | Changes that. Takes a scope, a mirror or `Nil`. A scope can't become its own ancestor |
| `freeze`, `frozen?` | See [Freezing](#freezing) |

A mirror of a running scope also knows about the call:

| Method | What it returns |
| --- | --- |
| `caller` | A mirror of the scope that called it, or `Nil`, also when the call has finished |
| `function`, `args`, `receiver` | What was called, with what, and on which object |
| `throw(message)` | Raises an error that shows the code in that scope as the place of the mistake |
| `file`, `line`, `message` | Where the code in that scope is now, and the name it's calling |

So a function can work on the variables of whoever called it, like `upvar` in Tcl:

```madi
double! := { name |
    there := Mirror.of(SCOPE).caller
    there.set(name, there.get(name) * 2)
}
total := 21
double!('total')
total               # => 42
```

### Looking at a value

`Mirror.of(value)` takes anything else too, and shows what's inside:

```madi
Dog := type { name : String; age := 0; speak := { | 'Woof' } }
rex := Dog { name = 'Rex' }
m := Mirror.of(rex)
m.type_name         # => 'Dog'
m.fields.keys       # => ['name', 'age']
m.get('name')       # => 'Rex'
m.get('speak')()    # => 'Woof'
```

| Method | What it returns |
| --- | --- |
| `type_name` | The name of its type |
| `fields` | A map with the fields of a record or its type, and the type of each, or `Nil` if it takes anything. Empty for anything else |
| `get(name)` | A slot of the value or its parents, without calling it. `Nil` if there's none |
| `names` | The names of its own slots, in the order that they were added in |
| `id` | A number for this object, counted from 1 in the order they're asked for. Integers get copied, so the same one can have different ids |

Everything in Madi also has names that start with `_`. Those are for the library, and an error for programs, just as [private names of your own types](language.md#private-names) are:

```madi
[1, 2]._id      # Error: _id is private to Madi. Write Mirror.of(value).id
```

Recordings from before that can still use them. Only tests of Madi itself need more, and write `Mirror.look_inside` at the start of the file.

### Which files can use it

Nobody has to look for functions like `double!` in a module that they use:

- **The file has to ask**, with [`needs(Mirror)`](language.md#what-a-file-may-use). Without that, it has no `Mirror` at all.
- **It still only reaches itself.** For a call from outside of the module, `caller` is `Nil`. It can use the variables of a scope that it's given, as it can without `Mirror`, but not see where that scope is from, swap its variables or freeze it.
- **It can't move blocks from outside**, since it could then give the names in them another meaning. So `Mirror.with(body, words)` only works for blocks of the same module.

The program that you start gets everything. To keep a small language in a file of its own, make it with [`Language`](languages.md), which works in a module too. If that isn't enough, the program can hand over all of its `Mirror`, as in `words := use('words') { Mirror = Mirror }`. That module can then look at everything, so only do that with your own.

## Running blocks in other scopes

`Mirror.with(block, scope)` runs a block with the names in the scope in front of everything the block already sees. A small language of your own can start like this. For one that also checks what's written in it, see [Small languages](languages.md):

```madi
style := { body : Function |
    words := { | padding := 16; hue := 28; SCOPE }
    result := words()
    Mirror.with(body, result)
    result
}

roomy := 24
card := style { padding = roomy }
card.padding        # => 24
card.hue            # => 28
```

Here `padding` is a word that only means something inside `style { ... }`, while `roomy` is an ordinary variable from outside. New variables in the block stay out of the result, and the words themselves keep seeing what's around the place they were written.

If the words have `_on_assign`, it gets the name and the value instead of the variable being changed. It's called for the words, and for names that aren't defined anywhere, so it can decide what `=` means:

```madi
fields := { body : Function |
    seen := []
    words := { |
        width := 0
        _on_assign := { name, value : Object | seen.push!(name ++ '=' ++ value.toString) }
        SCOPE
    }
    Mirror.with(body, words())
    seen
}
fields { width = 5; other = 6 }     # => ['width=5', 'other=6']
```

`_on_define` does the same for `name : Type` and `name : Type = value`. It gets the name and the type, and the value if there is one. Then the variable isn't defined, so the words can decide what a declaration means:

```madi
declared := { body : Function |
    seen := []
    words := { |
        _on_define := { name, kind | seen.push!(name ++ ' is ' ++ Mirror.of(kind).type_name) }
        _on_define += { name, kind, value | seen.push!(name ++ ' starts as ' ++ value.toString) }
        SCOPE
    }
    Mirror.with(body, words())
    seen
}
declared { a : Integer; b : Integer = 5 }     # => ['a is Integer', 'b starts as 5']
```

`Mirror.in(block, scope)` runs it as if it was written in the scope, so it sees nothing of where it came from:

```madi
x := 1
read_x := { | x }
other := { | x := 2; SCOPE }
Mirror.in(@read_x, other())     # => 2
read_x                                      # => 1
```

- More arguments after the scope are passed to the block.
- `move_in` and `move_with` return the moved function instead of running it.
- Only functions written in Madi can be moved.

## Freezing

Freezing fixes the variables of a scope for good. Nothing can define or replace one, and its parent can't change:

```madi
make := { | n := 0; items := [1]; SCOPE }
s := make()
Mirror.of(s).freeze
s.n = 5             # Error: Cannot change n, which is frozen
s.more := 1         # Error: Cannot define more in something frozen

s.items.push!(2)
s.items             # => [1, 2]
```

The values can still change, as the list shows. There's no way to unfreeze.

## Running text as code

`Madi.parse` reads code from a string, and `in` runs it in a scope. The scope decides every name the code can use. The same code can run in many scopes:

```madi
sum := Madi.parse('a + b')
small := { | a := 1; b := 2; SCOPE }
large := { | a := 10; b := 20; SCOPE }
sum.in(small())     # => 3
sum.in(large())     # => 30
```

This gives the code whatever that scope can reach, including built-in names if they're around it. For code you don't trust, use a sealed world.

## Sealed worlds

`Scope.sealed` makes a scope with nothing around it. Code in it can only use the words that you put there:

```madi
secret := 'host only'

words := { |
    greet := { name | secret ++ ', ' ++ name }
    SCOPE
}
world := Scope.sealed(words(), Core)

Madi.parse("greet('you')").in(world)     # => 'host only, you'
Madi.parse('secret').in(world)           # Error: Unknown word secret
Madi.parse("File.new('x')").in(world)    # Error: Unknown word File
```

`greet` still works from where it was written, but the program can't follow it there.

`Core` holds the basics: `if`, `while`, `loop`, `once`, `break`, `return`, `leave`, `redo`, `retry`, `throw`, `try`, `catch`, `finally`, `read_only`, `type`, `action`, `one_of`, `race`, `expect`, `expect_error`, `write`, `writeLine`, and the types that don't reach outside, such as `Address`, `API`, `CSV`, `Decimal`, `Gzip`, `Hash`, `Heap`, `JSON`, `List`, `Map`, `Money`, `Number`, `Secret`, `TOML`, `YAML` and `Zip`. Files, `Mirror` and `Madi` aren't in it. Leave `Core` out for a world with only your words.

Your words win over the ones in `Core`, so add your own `write` and `writeLine` if the code shouldn't print, or should print somewhere else. `Core.with { .writeLine := { args... | Nil } }` makes another `Core`, for [files](language.md#what-a-file-may-use).

What to know when you use one:

- **Words are copies.** A program can replace a word for itself without changing the original.
- **Types freeze.** Making the first world freezes the built-in types for the whole program. `Madi.parse` makes one too. So extend built-in types before that.
- **An object brings its type.** If a program gets an open `File`, it can open other files. Give it functions instead.
- **A program can still loop forever** or use a lot of memory. There are no limits on that.
- **`Mirror` is safe to add as a word.** In a world it only shows the scopes of that world.

The files of modules are in a world like this too, but [ask for more words](language.md#what-a-file-may-use) themselves. Those don't freeze the types for the program, only for the files.

A sealed world is what [record and replay](record-and-replay.md) is built on, and the languages in the [playground](playground.md) are good examples of whole vocabularies.
