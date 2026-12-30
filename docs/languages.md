# Small languages

`Language` makes a small language for one kind of thing, such as configuration, a menu or a level of a game. You define which words there are and what goes where. Programs in it are ordinary Madi with those words added, and mistakes are errors in terms of that language, at the line where they are.

- [A first one](#a-first-one)
- [The definition](#the-definition)
- [What a setting can be](#what-a-setting-can-be)
- [Building on another language](#building-on-another-language)
- [Using what's in a program](#using-whats-in-a-program)
- [What gets checked](#what-gets-checked)
- [Names that are taken](#names-that-are-taken)
- [Checking without running](#checking-without-running)
- [What it can't do](#what-it-cant-do)

## A first one

```madi
Menu := Language.new {
    menu := word { has(some(dish)) }
    dish := word { name : String |
        price : Number.from(0)
        size : one_of('small', 'large') = 'large'
        spicy : Boolean = False
        check { d | d.spicy && d.size == 'small' ? 'a spicy dish cannot be small' }
    }
}

tree := Menu.tree {
    dish('Soup') { price = 4.5; size = 'small' }
    ['Rice', 'Noodles'].each { name | dish(name) { price = 9 } }
}
tree.all('dish').map { d | d.price }    # => [4.5, 9, 9]
tree.all('dish').at(0).spicy            # => False

Menu.tree { dish('Soup') { prize = 4 } }                    # Error: dish has no prize. Did you mean price?
Menu.tree { dish('Soup') { price = 4; size = 'big' } }      # Error: size of dish must be one of 'small', 'large', not 'big'
Menu.tree { dish('Soup') }                                  # Error: dish needs price, which is a Number from 0
```

The bigger example is [`extra/compose.madi`](../extra/compose.madi), which makes files for Docker Compose.

## The definition

A definition is Madi code. Each `name := word { ... }` in it is a word. The first one is what the whole program is in, so a program doesn't write that one. Words can use each other in any order.

The arguments of a word are in front of the `|`, as in a function. `name : Type` in a word is a setting, the same as a field in a [record](types.md#records):

| In a word | Meaning |
| --- | --- |
| `word { name : String \| ... }` | It's used as `server('web')`. An argument is a setting too |
| `port : Integer` | A setting, which is needed |
| `port : Integer?` | It can be left out, and is `Nil` then |
| `port : Integer = 80` | It has a default. With `= Nil`, it can be left out too |
| `has(server, maybe(database))` | What can be in it. See below for how many |
| `has_in_order(maybe(title), many(text))` | The same, but only in this order |
| `never(form)` | Not anywhere inside of it, however deep |
| `needs(image, build)` | It needs at least one of these settings |
| `cert.needs(key)` | One setting needs another |
| `image.not_with(build)` | They can't both be there |
| `unique(port)` | No two of this word in a program have the same one |
| `check { s \| ... }` | A rule in code. It gets each part with this word, and gives the text of the error if something is wrong |

| In `has` | How many |
| --- | --- |
| `server` | Exactly one |
| `maybe(server)` | At most one |
| `some(server)` | One or more |
| `many(server)` | Any number |
| `either(text, box)` | One of these. `some`, `many` and `maybe` can also have several, as in `many(text, box)` |

A text at the end of `needs` or `not_with` is added to its error. An argument that needs more than the name of a type gets a line of its own in the word, as in `word { volume | volume : name_of(volume) }`.

A mistake in the definition is an error at its line, even if no program uses that word:

```madi
Language.new { menu := word { has(dsh) } }                      # Error: Unknown word dsh
Language.new { menu := word { seats : Integer = 'many' } }      # Error: seats of menu must be an Integer, not 'many'
```

Write words, settings and rules directly in the definition, and not in a loop or a function. It works, but a program that only reads the code can't follow it. The same goes for `check`, so use the other rules if you can.

## What a setting can be

Any [type](types.md): `String`, `Boolean`, one you declared yourself, `one_of('small', 'large')`, `list_of(Integer)`, a range such as `Integer.from(1, 9)`, or `Object` for anything. A `Function` is a block, for something that happens later.

`name_of(server)` is the first argument of a `server` somewhere in the same program, before or after this one. Those have to be unique then.

```madi
Money := type { cents : Integer }
Shop := Language.new {
    shop := word { has(many(tea, offer)) }
    tea := word { name : String | price : Money }
    offer := word { teas : list_of(name_of(tea)) }
}
Shop.tree { tea('Oolong') { price = 5 } }       # Error: price of tea must be a Money, not 5
Shop.tree { offer { teas = ['Oolong'] } }       # Error: teas of offer on line 1 is 'Oolong', but there is no tea with that name
```

## Building on another language

`Language.new` can start with everything that another language has. New words are added, and one with the same name replaces the old one everywhere. `word(dish)` starts with what `dish` has:

```madi
Dinner := Language.new(Menu) {
    drink := word { name : String | }
    menu := word(menu) { has(many(drink)) }
    dish := word(dish) { price : Number.from(10) }
}
Dinner.tree { dish('Soup') { price = 12 }; drink('Tea') } .one('drink').name    # => 'Tea'
Dinner.tree { dish('Soup') { price = 4 } }  # Error: price of dish must be a Number from 10, not 4
```

`Menu` stays the same.

## Using what's in a program

`tree` runs a block, and gives what's in it if all of it is right. It's a part with other parts in it:

| Method | What it gives |
| --- | --- |
| `price`, or another setting | Its value, or its default. A function runs, as in a record |
| `get('price')` | The same, but gives a function without running it |
| `has?('price')` | Whether the program has set it |
| `all('dish')`, `one('dish')` | The parts with that word, and the first one or `Nil` |
| `parts` | All of them, in the order of the program |
| `names` | The settings that the program has set |
| `tag`, `line` | The word, and the line it's on |

`output` adds a method that makes something out of a tree:

```madi
Menu.output('text') { menu |
    menu.all('dish').map { d | d.name ++ ': $' ++ d.price.toString } .join(', ')
}
Menu.text { dish('Soup') { price = 4 } }    # => 'Soup: $4'
```

`shortcut` adds a word that stands for others:

```madi
Menu.shortcut('special') { name | dish(name ++ ' of the day') { price = 7 } }
Menu.text { special('Soup') }               # => 'Soup of the day: $7'
```

To [record and replay](record-and-replay.md#adding-words) a program with such a language in it, give it a word that calls `tree` with a block.

## What gets checked

- Words in the wrong place, too many or too few of them, and their order
- Settings that don't exist, are missing or are given twice
- Values, including names of things that aren't there

What depends on the whole program, such as a name that's used twice, is an error at the end. It says which line is wrong.

## Names that are taken

A word on its own that needs something is about your variable with that name, if you have one. So this works:

```madi
price := 5
Menu.text { dish('Soup') { price = price } }    # => 'Soup: $5'
```

- `price = 5` in a `dish` is always the setting. Your variable stays the same.
- `price += 1` is an error in there. Change the variable outside of the block.
- With something in parentheses, it's always the word of the language.
- A misspelled setting that happens to be the name of a variable changes that variable instead.

## Checking without running

`problem` says what's wrong with a value or with a word inside of another one, and gives `Nil` if it's fine.

```madi
Menu.problem('dish', 'price', -1)   # => 'price of dish must be a Number from 0, not -1'
Menu.problem('dish', 'price', 1)    # => Nil
Menu.problem('dish', 'dish')        # => 'Cannot put dish in dish, which takes nothing. It goes in menu'
```

## What it can't do

- Text between words, as in a document. [HTML](html.md) has its own way for that.
- Values with a grammar of their own, such as `'1px solid red'` in [CSS](css.md).
- Formulas, such as the condition of a database query.
- Rules that depend on the value of another setting, except with `check`, or on what the word is in.
- Settings with a choice between types, such as a number or `'auto'`.
- Words that give a value, such as `many(...)` in a definition, or that name something with `:=`. That's why the language for definitions isn't made with `Language` itself.
- Suggestions for a misspelled word. It's an `Unknown word`, like everywhere else.

HTML and CSS share how errors find their line, how names work and how they read rules about attributes with `Language`, but they have tables of their own.
