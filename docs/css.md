# CSS

`CSS` has a word for each common property of CSS. It makes styles for [HTML](html.md), and raises an error for a value that the property can't have. Browsers skip those without saying anything.

- [Styles](#styles)
- [Values](#values)
- [What gets checked](#what-gets-checked)
- [States and screens](#states-and-screens)
- [Themes](#themes)
- [Changing and combining](#changing-and-combining)
- [What depends on data](#what-depends-on-data)
- [Whole pages](#whole-pages)
- [Animations and variables](#animations-and-variables)
- [Anything else](#anything-else)
- [Names that are taken](#names-that-are-taken)
- [Checking without running](#checking-without-running)
- [What's not checked](#whats-not-checked)

## Styles

```madi
card := CSS.style {
    padding = 12.px
    color = '#17171a'
    hover { color = 'black' }
}
HTML.part { div { class = card; text('Tea') } }     # => '<div class="s1">Tea</div>'
CSS.text    # => '.s1{padding:12px;color:#17171a}.s1:hover{color:black}'
```

A style is a value, and stands for the name of its class. So a misspelled style is an error like any other misspelled name, and nobody has to think of names for classes.

`CSS.text` is everything made so far, to put in the `head` with `style(CSS.text)`. Make the styles before that. The same style made twice is only there once.

`CSS.new` makes a set of its own, with the same methods. If two sets are on the same page, give one a start for its names, as in `CSS.new('shop')`.

## Values

For a hyphen in the name of a property, write `_`. A value is one of these:

| Written | In CSS |
| --- | --- |
| `12.px`, `1.5.rem`, `50.percent`, `1.fr`, `200.ms`, `90.deg` | A number with a unit |
| `'grid'`, `'1px solid red'` | Text, which is checked in the same way |
| `0.5` | A number |
| `[1.px, 'solid', 'red']` | A list has spaces in between |
| `[['color', 1.s], ['opacity', 2.s]]` | A list of lists has commas |
| `clamp(20.px, 5.vw, 40.px)`, `rgb('1 2 3')`, `linear_gradient('red', 'blue')` | Functions, with commas between the arguments |
| `quote('text')`, `url('a.png')` | Text in quotes for `content`, and an address |
| `important('red')` | Adds `!important` |
| `Nil` | Leaves the property out |

Times are the same ones as [everywhere else](library.md#duration), so `1.min` works too and is written as `60s`.

Units can be added and multiplied. The browser works out what Madi can't:

```madi
12.px + 3.px                # => 15px
(100.percent - 20.px) / 2   # => calc((100% - 20px) / 2)
1.px + 1.s                  # Error: calc cannot mix a length and a time in calc(1px + 1s)
```

Numbers get their other units when `CSS` is used for the first time. If there are [sealed worlds](scopes.md#sealed-worlds), that has to be before the first one. Files that are loaded with `require` don't matter for this.

## What gets checked

The error is at the line in your program where the mistake is:

```madi
CSS.style { colr = 'red' }              # Error: There is no property colr. Did you mean color?
CSS.style { width = 12 }                # Error: width cannot be 12 without a unit. Use 12.px or another one
CSS.style { display = 'gird' }          # Error: display cannot be gird. Did you mean grid?
CSS.style { border = '1px sold red' }   # Error: border cannot have sold after 1px. Did you mean solid?
CSS.style { padding = -4.px }           # Error: padding cannot be -4px. It can be a length such as 12.px or a percentage of at least 0
CSS.style { width = 'calc(1px + 2)' }   # Error: width cannot mix a length and a number without a unit in calc(1px + 2)
CSS.style { gap = 1.px; gap = 2.px }    # Error: gap is given twice
CSS.style { padding_left = 1.px; padding = 2.px }   # Error: padding would undo padding_left, so it has to come before it
```

## States and screens

A block inside of a style is for a state, for part of the element, or for some screens. They can be in each other:

```madi
CSS.style {
    color = 'black'
    hover { color = 'blue' }
    before { content = quote('→') }
    nth_child('odd') { background = '#eee' }
    attribute('aria-pressed', 'true') { font_weight = 700 }
    below(600.px) { padding = 8.px }
    dark { color = 'white' }
}
```

| Words | When it counts |
| --- | --- |
| `hover`, `focus_visible`, `active`, `disabled`, `checked`, `first_child`, ... | The states of CSS, with `_` for a hyphen |
| `nth_child(which)`, `nth_last_child`, `nth_of_type`, `nth_last_of_type` | A number, `'odd'`, `'even'` or something like `'3n+1'` |
| `attribute(name, value)` | The element has the attribute with this value |
| `before`, `after`, `placeholder`, `marker`, `selection`, `backdrop`, ... | A part of the element |
| `below(size)`, `above(size)` | The width of the window. `above` includes the size and `below` doesn't |
| `dark`, `light`, `reduced_motion`, `more_contrast`, `can_hover`, `printing` | What the person or the device prefers |

## Themes

Colors and sizes that belong together fit in a [record](types.md#records), so each has a type and a name that's checked. Changing one changes every style that uses it:

```madi
Color := CSS.Color
Length := CSS.Length
Theme := type { ink : Color, paper : Color, gap : Length = 12.px }

theme := Theme { ink = CSS.color('#17171a'), paper = CSS.light_dark('#fff', '#222') }
CSS.style { color = theme.ink; background = theme.paper; padding = theme.gap * 2 }
CSS.style { color = theme.inc }     # Error: Theme has no inc. Did you mean ink?
Theme { ink = 5.px, paper = CSS.color('white') }    # Error: ink of Theme must be a Color, not a Length
```

The types are `CSS.Color`, `Length`, `Percentage`, `Size` for a length, a percentage or both, `Angle`, `Time`, and `Value` for all of them. `CSS.color` makes a color from text. The functions, such as `light_dark` and `clamp`, are there as methods of `CSS` too.

## Changing and combining

`with` makes another style with some of it changed:

```madi
month := CSS.style { font_size = 14.px; opacity = 0.5; hover { opacity = 1 } }
this_month := month.with { opacity = 1; font_weight = 700 }
```

`add(style)` puts all of a style into the one it's in. An element can also have many, as in `class = [card, wide]`. If two of them set the same property, the one that was made last wins, in whichever order they're listed.

## What depends on data

A style for every value would add up, so use `CSS.inline` for the `style` attribute of a single element. It only takes properties:

```madi
HTML.part { div { style = CSS.inline { width = 30.percent } } }     # => '<div style="width:30%"></div>'
```

## Whole pages

`CSS.element` is for every element with that name, or `'*'` for all of them:

```madi
page := CSS.new
page.element('*') { box_sizing = 'border-box' }
page.element('button', 'input') { font = 'inherit' }
page.text   # => '*{box-sizing:border-box}\nbutton,input{font:inherit}'
```

## Animations and variables

`keyframes` gives the name for an animation:

```madi
spin := CSS.keyframes { from { rotate = 0.deg }; at(50.percent) { opacity = 0.5 }; to { rotate = 360.deg } }
CSS.style { animation = [spin, 1.s, 'linear', 'infinite'] }
```

A theme doesn't need variables of CSS. They're for something outside of Madi, such as a script, that reads or changes them. `variable` makes one and gives a value of the same type. In text, `var(--tag)` is checked as what the variable was made with:

```madi
tag := CSS.variable('--tag', '#ffd60a')
CSS.style { background = tag; color = 'var(--tag)' }
CSS.style { color = 'var(--tga)' }  # Error: color has var(--tga), but CSS.variable never made it. Did you mean --tag?
CSS.style { width = tag }           # Error: width cannot be #ffd60a. It can be a length such as 12.px or a percentage of at least 0, fit_content(), auto, fit-content, max-content or min-content
```

## Anything else

CSS is large and still growing, so not all of it is here. `raw` puts something in without checking it:

```madi
CSS.style {
    raw('corner-shape', 'squircle')
    raw('& > li + li') { margin_top = 4.px }
    raw('@container (width > 400px)') { gap = 8.px }
}
```

With a block, `&` stands for the element with the style. What's in the block is checked as usual.

## Names that are taken

Inside of a style, the names of properties, states and functions win over your variables. One on its own is still your variable, as in `gap = gap`. It's the same as [in HTML](html.md#names-that-are-taken).

A misspelled property that happens to be the name of a variable around the style changes that variable instead.

## Checking without running

The rules are tables of text, and `CSS.rules` gives them by name. They say what each property can be in the [notation of the standards](https://developer.mozilla.org/docs/Web/CSS/Value_definition_syntax), so a program can read them without running a style. `CSS.problem` uses them on a value, and gives `Nil` if it's fine:

```madi
CSS.problem('width', '12')      # => 'width cannot be 12 without a unit. Use 12.px or another one'
CSS.problem('width', '12px')    # => Nil
CSS.rules.keys.sort             # => ['counted', 'descriptions', 'everywhere', 'functions', 'left_out', 'properties', 'screens', 'shorthands', 'states', 'types', 'units']
```

`HTML.rules` has the rules of HTML, which are written in Madi in `stdlib/HTMLRules.madi`. For each element it says what the element `is`, what it `takes`, what can `never` be in it, which attributes it `has`, and if it's `void`:

```madi
HTML.rules.at('elements').at('ul').at('takes')     # => ['li', 'script', 'template']
```

A few rules of HTML are code, so `HTML.problem` knows more than this.

## What's not checked

- How it looks, such as text that doesn't fit or colors that are too close.
- Properties that do nothing where they are, such as `gap` without a grid or flex.
- If a font, an animation given as text, or a grid area with that name exists.
- If every browser has it. The rules are from [MDN](https://github.com/mdn/data), without what's experimental. A few values only work in some browsers.
- If a style is in the page. One that's made after `CSS.text` was used, or with another `CSS.new`, isn't.

Checking takes a few milliseconds for a value that wasn't used before, and a quarter of one after that. So make styles once, outside of what's drawn again and again.

The tests in `tests/lang/css-conformance.madi` compare the answers with those of Chromium.
