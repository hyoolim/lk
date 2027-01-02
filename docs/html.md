# HTML

`HTML` has a word for every element of HTML. It makes a string, and throws an error for anything that the [HTML standard](https://html.spec.whatwg.org) doesn't allow. The rules are from its version of 16 December 2026.

- [Pages](#pages)
- [Text and attributes](#text-and-attributes)
- [What gets checked](#what-gets-checked)
- [Elements of your own](#elements-of-your-own)
- [Parts to use again](#parts-to-use-again)
- [Words that use these](#words-that-use-these)
- [Names that are taken](#names-that-are-taken)
- [What's not checked](#whats-not-checked)

## Pages

```madi
page := HTML.page {
    lang = 'en'
    head { title('Tea') }
    body {
        h1('Tea & more')
        ul { ['Green', 'Black'].each { name | li(name) } }
        p { text('See '); a { href = '/all'; text('all of them') } }
    }
}
page.starts_with?('<!DOCTYPE html><html lang="en">')   # => True
```

`HTML.part` makes a part of a page, without `html`, `head` and `body`. With the name of an element, it makes something that goes in there:

```madi
HTML.part { p('Hi') }                                   # => '<p>Hi</p>'
HTML.part('ul') { li('One') }                           # => '<li>One</li>'
```

It's all ordinary Madi, so loops, conditions and functions work inside of a page.

## Text and attributes

- An element takes text, a block, or text and then a block. `text` adds more text. Text is always escaped, so `<b>` in it is shown as it is.
- `br`, `img` and the others that can't have anything in them only take a block for their attributes. `br` on its own is enough.
- An element with nothing in it is `p('')`.
- `=` in a block sets an attribute. For a hyphen, write `_`, as in `aria_label = 'Close'` or `data_id = 5`. With `attribute('data-id', 5)` the name can also come from a variable.
- Attributes such as `disabled` are `True` or `False`.
- `Nil` leaves an attribute out.
- `class`, `rel` and others with many words also take a list.

```madi
HTML.part { input { type = 'checkbox'; checked = True; disabled = False } }     # => '<input type="checkbox" checked>'
```

## What gets checked

The error is at the line in your program where the mistake is:

```madi
HTML.part { span { div('a') } }     # Error: Cannot put div in span, which only takes phrasing content
HTML.part { div { li('a') } }       # Error: Cannot put li in div, which only takes flow content. It goes in ol, ul or menu
HTML.part { a { button('a') } }     # Error: Cannot put button anywhere inside a, since it is interactive
HTML.part { button { type = 'big' } }   # Error: type of button must be one of 'submit', 'reset', 'button', not 'big'
HTML.part { img { src = 'a.png' } } # Error: img needs alt. Use alt = '' if it's only there for looks
```

"Block" and "inline" elements are called flow and phrasing content in the standard. Some elements, such as `a` and `ins`, take whatever the element around them does. So a `div` can be in an `a`, but not if that's in a `p`.

| Checked | Examples |
| --- | --- |
| What can be in an element | `li` only in lists, no `div` in `p` |
| What can't be anywhere inside | `a` in `a`, `form` in `form`, headings in `address` |
| Order and number | `thead` before `tbody`, one `title`, `dd` after `dt` |
| Attributes of each element, and which ones it needs | `href` on `a`, `alt` on `img` |
| Values | Numbers, addresses without spaces, lists of allowed values, `srcset`, and which `rel` goes on which element |
| Attributes that depend on others | `placeholder` only on some types of `input` |
| Ids | Used once. In a whole page, `for`, `list`, `form` and others also have to point to something |

For styles that are checked too, see [CSS](css.md).

## Elements of your own

`custom` adds a custom element, which the browser gets as it is. Its name needs a hyphen, and the word for it has `_` there. The list has the attributes it can have. Without one, it can have any:

```madi
HTML.custom('date-picker', ['min', 'max'])
HTML.part { p { date_picker { min = '2026-01-01' } } }  # => '<p><date-picker min="2026-01-01"></date-picker></p>'
```

Give the list if you can. It finds misspelled attributes, and an attribute that isn't in it changes a variable with the same name instead, if the program has one.

`shortcut` adds a word that stands for elements there already are. What it makes is checked like everything else:

```madi
HTML.shortcut('card') { heading, body |
    section { class = 'card'; h2(heading); body() }
}
HTML.part { card('Tea') { p('Hot') } }  # => '<section class="card"><h2>Tea</h2><p>Hot</p></section>'
```

An attribute that's set in the block of `card` goes on its outer element, here the `section`.

Both add the word for the whole program. To keep words apart, make your own with `HTML.new`, which has the same methods.

## Parts to use again

`HTML.tree` checks a part like `HTML.part` does, but gives its elements instead of a string. `add` puts it into a page, as often as you want. It only checks what depends on where it is, so this is quicker than making the part again:

```madi
row := HTML.tree { p('Tea') }
HTML.part { div { add(row); add(row) } }    # => '<div><p>Tea</p><p>Tea</p></div>'
HTML.part { span { add(row) } }     # Error: Cannot put what HTML.tree gives in span, which only takes phrasing content
```

A tree can also be drawn in another way than as a string. Its `parts` are strings and elements. An element has a `tag`, `names` of attributes, `get(name)` for the value of one, the `line` it's from, and `parts` of its own:

```madi
row.parts.at(0).tag     # => 'p'
row.parts.at(0).parts   # => ['Tea']
```

[`Markdown.tree`](library.md#markdown) gives one from Markdown.

## Words that use these

`HTML.words` is a scope with all of the words. With [`Mirror.move_with`](scopes.md) you can write words of your own with them, for a program that doesn't see the ones of HTML itself. The [playground](playground.md) is made like that.

```madi
make := { |
    price := { amount | element('strong', '$' ++ amount.to_string) }
    SCOPE
}
make = Mirror.move_with(@make, HTML.words)
HTML.part { p { Mirror.with({ price(5) }, make()) } }     # => '<p><strong>$5</strong></p>'
```

`element` makes an element by its name, for when a word of yours has the same one. `tree` is like `HTML.tree`, for a block that's among the words already.

## Names that are taken

Inside of a page, the names of elements and attributes win over your variables. One on its own that would mean nothing there is still your variable:

```madi
title := 'Tea'
HTML.part { h1(title) }     # => '<h1>Tea</h1>'
HTML.part { h1(summary) }   # Error: summary needs what's in it, such as summary('') for nothing. If summary should be a variable, it needs another name here
```

`title('Tea')` is always the element, and `title = 'Tea'` the attribute. `br` and other elements that have nothing in them are always the element too. `width += 1` is an error if `width` is a variable outside of the page.

Arguments of a block inside of the page are fine, as in `labels.each { label | p(label) }`.

## What's not checked

- `svg` and `math` aren't there, since they have standards of their own.
- Scripts, CSS that's written as text, dates in `datetime`, languages, hashes in `integrity`, `allow` of `iframe` and most of what addresses can be.
- Which `role` and `aria-` attributes fit an element. Only their names are checked.
- If the rows and columns of a table add up.
- What's in a `template`, since it can go anywhere.

`HTML.problem` says what's wrong without making a page, and gives `Nil` if it's fine. What an element is in can be more than one, from the outside in:

```madi
HTML.problem('span', 'div')            # => 'Cannot put div in span, which only takes phrasing content'
HTML.problem('p a', 'button')          # => 'Cannot put button anywhere inside a, since it is interactive'
HTML.problem('p', 'em')                # => Nil
HTML.problem('button', 'type', 'big')  # => "type of button must be one of 'submit', 'reset', 'button', not 'big'"
HTML.problem('img', ['src'])           # => "img needs alt. Use alt = '' if it's only there for looks"
```

[`madi check`](check.md) uses these to find mistakes in a program without running it.

`alt` is always needed for `img`, although the standard has a few exceptions. A `script` with `src` has to be empty, although the standard allows comments in it.

A page takes a bit under a millisecond for each element. [Parts to use again](#parts-to-use-again) take less.

The tests in `tests/lang/html_conformance.madi` compare which elements can be in each other with the answers of the [W3C checker](https://validator.w3.org/nu/). `make standard` and `make validators` compare the rules with the standard's own tables, and with two other validators on random pages.
