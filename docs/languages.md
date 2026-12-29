# Small languages

`Language` makes a small language for one kind of thing, such as configuration, a menu or a level of a game. You write down which words there are and what goes where. Programs in it are ordinary Link with those words added, and mistakes are errors in terms of that language, at the line where they are.

- [A first one](#a-first-one)
- [The table](#the-table)
- [What a setting can be](#what-a-setting-can-be)
- [Using what's in a program](#using-whats-in-a-program)
- [What gets checked](#what-gets-checked)
- [Rules that don't fit in the table](#rules-that-dont-fit-in-the-table)
- [Names that are taken](#names-that-are-taken)
- [Checking without running](#checking-without-running)
- [What it can't do](#what-it-cant-do)

## A first one

```link
Menu := Language.new('
    menu
        has dish+
    dish name
        price : number from 0
        size : small | large = large
        spicy : boolean = False
')

tree := Menu.tree {
    dish('Soup') { price = 4.5; size = 'small' }
    ['Rice', 'Noodles'].each { name | dish(name) { price = 9 } }
}
tree.all('dish').map { d | d.price }    # => [4.5, 9, 9]
tree.all('dish').at(0).spicy            # => False

Menu.tree { dish('Soup') { prize = 4 } }                    # Error: dish has no prize. Did you mean price?
Menu.tree { dish('Soup') { price = 4; size = 'big' } }      # Error: size of dish must be one of 'small', 'large', not 'big'
Menu.tree { dish('Soup') }                                  # Error: dish needs price, which is a number from 0
```

The bigger example is [`extra/compose.lk`](../extra/compose.lk), which makes files for Docker Compose.

## The table

A word is at the start of a line, with the names of its arguments behind it. What's true about it is on the lines below, further to the right. The first word is what the whole program is in, so a program doesn't write that one.

| Line | Meaning |
| --- | --- |
| `server name size?` | A word that's used as `server('web')` or `server('web', 5)` |
| `has server+ database? on*` | What can be in it: `+` for one or more, `?` for at most one, `*` for any number, and exactly one without a mark |
| `has in order title? text*` | The same, but only in this order |
| `never form` | Not anywhere inside of it, however deep |
| `port : integer` | A setting, which is needed |
| `port : integer?` | It can be left out, and is `Nil` then |
| `port : integer = 80` | It has a default |
| `needs image or build` | It needs at least one of these settings |
| `cert needs key` | One setting needs another. With `cert ca needs key`, both do |
| `image not with build` | They can't both be there |
| `unique port` | No two of this word in a program have the same one |
| `size = small \| large` | At the start of a line, this gives a name to some words to choose from, or to a group of words for `has` and `never` |
| `# ...` | A comment |

An argument is a setting too. It's text, unless there's a line for it such as `size : integer`. Something in parentheses at the end of a rule with `needs` or `not with` is added to its error.

## What a setting can be

| Kind | Values |
| --- | --- |
| `text`, `boolean`, `any` | |
| `integer`, `number` | Also with a range: `integer from 1 to 9`, `number from 0`, `integer to 5` |
| `small \| large` | One of these words. Put a word in quotes if it has spaces or is the name of a kind, as in `'text' \| 'number'` |
| `integer \| auto` | Kinds and words can be mixed |
| `list of integer` | A list where each is one |
| `name of server` | The first argument of a `server` somewhere in the same program, before or after this one. Those have to be unique then |
| `function` | A block, for something that happens later |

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

```link
Menu.output('text') { menu |
    menu.all('dish').map { d | d.name ++ ': $' ++ d.price.toString } .join(', ')
}
Menu.text { dish('Soup') { price = 4 } }    # => 'Soup: $4'
```

`shortcut` adds a word that stands for others:

```link
Menu.shortcut('special') { name | dish(name ++ ' of the day') { price = 7 } }
Menu.text { special('Soup') }               # => 'Soup of the day: $7'
```

To [record and replay](record-and-replay.md#adding-words) a program with such a language in it, give it a word that calls `tree` with a block.

## What gets checked

- Words in the wrong place, too many or too few of them, and their order
- Settings that don't exist, are missing or are given twice
- Values, including names of things that aren't there

What depends on the whole program, such as a name that's used twice, is an error at the end. It says which line is wrong.

## Rules that don't fit in the table

`check` adds a rule in code, which gets each part with that word. If something is wrong, it gives the text of the error:

```link
Menu.check('dish') { d | d.spicy && (d.size == 'large') ? 'a spicy dish cannot be large' }
Menu.text { dish('Curry') { price = 9; spicy = True } }     # Error: a spicy dish cannot be large
```

Use the table if you can, since only that can be read without running a program.

## Names that are taken

A word on its own that needs something is about your variable with that name, if you have one. So this works:

```link
price := 5
Menu.text { dish('Soup') { price = price } }    # => 'Soup: $5'
```

- `price = 5` in a `dish` is always the setting. Your variable stays the same.
- `price += 1` is an error in there. Change the variable outside of the block.
- With something in parentheses, it's always the word of the language.
- A misspelled setting that happens to be the name of a variable changes that variable instead.

## Checking without running

`problem` says what's wrong with a value or with a word inside of another one, and gives `Nil` if it's fine. `rules` gives the table.

```link
Menu.problem('dish', 'price', -1)   # => 'price of dish must be a number from 0, not -1'
Menu.problem('dish', 'price', 1)    # => Nil
Menu.problem('dish', 'dish')        # => 'Cannot put dish in dish, which takes nothing. It goes in menu'
```

## What it can't do

- Text between words, as in a document. [HTML](html.md) has its own way for that.
- Values with a grammar of their own, such as `'1px solid red'` in [CSS](css.md).
- Formulas, such as the condition of a database query.
- Rules in the table that depend on the value of another setting, or on what the word is in. Use `check` for the first.
- Suggestions for a misspelled word. It's an `Unknown word`, like everywhere else.

HTML and CSS share how errors find their line, how names work and how they read rules about attributes with `Language`, but they have their own tables.
