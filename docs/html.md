# HTML

`HTML` has a word for every element of HTML. It makes a string, and raises an error for anything that the [HTML standard](https://html.spec.whatwg.org) doesn't allow. The rules are from its version of 16 December 2026.

- [Pages](#pages)
- [Text and attributes](#text-and-attributes)
- [What gets checked](#what-gets-checked)
- [Elements of your own](#elements-of-your-own)
- [Names that are taken](#names-that-are-taken)
- [What's not checked](#whats-not-checked)

## Pages

```link
page := HTML.page {
    lang = 'en'
    head { title('Tea') }
    body {
        h1('Tea & more')
        ul { ['Green', 'Black'].each { name | li(name) } }
        p { text('See '); a { href = '/all'; text('all of them') } }
    }
}
page.startsWith('<!DOCTYPE html><html lang="en">')     # => True
```

`HTML.part` makes a part of a page, without `html`, `head` and `body`. With the name of an element, it makes something that goes in there:

```link
HTML.part { p('Hi') }                                   # => '<p>Hi</p>'
HTML.part('ul') { li('One') }                           # => '<li>One</li>'
```

It's all ordinary Link, so loops, conditions and functions work inside of a page.

## Text and attributes

- An element takes text, a block, or text and then a block. `text` adds more text. Text is always escaped, so `<b>` in it is shown as it is.
- `br`, `img` and the others that can't have anything in them only take a block for their attributes. `br` on its own is enough.
- An element with nothing in it is `p('')`.
- `=` in a block sets an attribute. For a hyphen, write `_`, as in `aria_label = 'Close'` or `data_id = 5`. With `attribute('data-id', 5)` the name can also come from a variable.
- Attributes such as `disabled` are `True` or `False`.
- `Nil` leaves an attribute out.
- `class`, `rel` and others with many words also take a list.

```link
HTML.part { input { type = 'checkbox'; checked = True; disabled = False } }     # => '<input type="checkbox" checked>'
```

## What gets checked

The error is at the line in your program where the mistake is:

```link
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
| Values | Numbers, addresses without spaces, and lists of allowed values |
| Attributes that depend on others | `placeholder` only on some types of `input` |
| Ids | Used once. In a whole page, `for`, `list`, `form` and others also have to point to something |

## Elements of your own

`custom` adds a custom element, which the browser gets as it is. Its name needs a hyphen, and the word for it has `_` there. The list has the attributes it can have. Without one, it can have any:

```link
HTML.custom('date-picker', ['min', 'max'])
HTML.part { p { date_picker { min = '2026-01-01' } } }  # => '<p><date-picker min="2026-01-01"></date-picker></p>'
```

Give the list if you can. It finds misspelled attributes, and an attribute that isn't in it changes a variable with the same name instead, if the program has one.

`shortcut` adds a word that stands for elements there already are. What it makes is checked like everything else:

```link
HTML.shortcut('card') { heading, body |
    section { class = 'card'; h2(heading); body() }
}
HTML.part { card('Tea') { p('Hot') } }  # => '<section class="card"><h2>Tea</h2><p>Hot</p></section>'
```

An attribute that's set in the block of `card` goes on its outer element, here the `section`.

Both add the word for the whole program. To keep words apart, make your own with `HTML.new`, which has the same methods.

## Names that are taken

Inside of a page, the names of elements and attributes win over your variables. Using one by accident is an error that says so:

```link
title := 'Tea'
HTML.part { h1(title) }     # Error: title needs what's in it, such as title('') for nothing. If title should be a variable, it needs another name here
```

Arguments of a block inside of the page are fine, as in `labels.each { label | p(label) }`.

## What's not checked

- `svg` and `math` aren't there, since they have standards of their own.
- CSS, scripts, dates in `datetime`, languages and most of what addresses can be.
- Which `role` and `aria-` attributes fit an element. Only their names are checked.
- If the rows and columns of a table add up.
- What's in a `template`, since it can go anywhere.

`alt` is always needed for `img`, although the standard has a few exceptions.

A page takes a bit under a millisecond for each element.

The tests in `tests/lang/html-conformance.lk` compare which elements can be in each other with the answers of the [W3C checker](https://validator.w3.org/nu/).
