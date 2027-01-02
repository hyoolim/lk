# Apps for the web, the Mac, iOS and Android

This is an experiment. [`meals.madi`](meals.madi) finds recipes on the web, plans dinners and makes the shopping list, and uses every word there is. It says what's on the screen, and not what it looks like. In a browser it has the controls of the browser, on a Mac the ones of the Mac, on an iPhone the ones of iOS, and on Android the ones of Android. The program is the same file on all of them, and a [recording](../docs/record-and-replay.md) from one plays on the others.

- [The words](#the-words)
- [Drawing](#drawing)
- [Where the names are from](#where-the-names-are-from)
- [What a device has to do](#what-a-device-has-to-do)
- [Run it](#run-it)
- [In a window on a Mac](#in-a-window-on-a-mac)
- [What isn't there](#what-isnt-there)

## The words

They're in [`languages/app.madi`](languages/app.madi), with everything they can have. It's a [small language](../docs/languages.md), so a word in the wrong place is an error before any device sees it.

```
screen('Meals') {
    button('Add', 'sheet=meal') { kind = 'main' }
    section('Beef') {
        more = 'more'
        item('1', 'Beef stew') { image = 'https://...'; open = 'open=1' }
    }
    if(opened != '') { screen('Beef stew', 'back') { ... } }
}
```

The block of a `screen` runs again after every step, so it can only change what it made itself, as with [`read_only`](../docs/types.md#read_only). Everything else changes in an `on`.

Most words say what something is for, and the device decides where it goes:

| Word | In a browser | On a Mac | On an iPhone | On Android |
| --- | --- | --- | --- | --- |
| `screen` in another one, such as the details of an item | Next to it, or in its place in a small window. The back button of the browser goes back too | Next to it. ⌘[ goes back | Slides in from the side, and a swipe goes back. On an iPad it's next to it | The same, and the back of Android works too. On a tablet it's next to it |
| `button` of the `screen` | Next to the title | In the toolbar. The `main` one is also in the File menu, with ⌘N | In the bar at the top | The `main` one is above the others at the bottom right, and the rest are in the bar at the top |
| `tab`, for the parts of an app | At the top, or at the bottom of a small window | In the sidebar, and in the Go menu with ⌘1 and so on | At the bottom, and at the top on an iPad | At the bottom, and at the side on a tablet |
| `sheet`, for one task | A dialog in the middle, or at the bottom of a small window | A dialog that belongs to the window. Escape cancels it | Slides up, and can be pulled down to cancel | The same |
| `submit` of its `form` | Below the fields | At the bottom right of a sheet, where Return does it too, and below the fields of a screen | At the top right of a sheet, and below the fields of a screen | Below the fields, next to Cancel |
| `item` with `done` | A round checkbox | A checkbox | A circle, as in Reminders | A checkbox |
| `item` with `remove` | A button | In the menu of the right button, and a button that's there while the pointer is on the line | A swipe | A swipe |
| `select` | A select box | A pop-up menu | A menu | A menu below the field |
| `field` for a `date` | The date field of the browser | The date field of the Mac | The date picker of iOS | The date picker of Material |
| `field` for a `time` | The time field of the browser | The time field of the Mac | The time picker of iOS | The time picker of Material |
| `field` for a `search` | A search field | In the toolbar, if it's on the first screen | A field, with Search on the keyboard | The same |
| `field` for a `number` with `min` and `max` | Buttons for one less and one more | A stepper | A stepper | Buttons for one less and one more |
| `slider` | A slider | A slider | A slider | A slider |
| `calendar`, a month where days can be marked | A table with buttons | Drawn by the window, since the one of the Mac can't mark days | The calendar of iOS | Drawn by the app, since the one of Material can't mark days |
| `progress` | A bar | A bar | A bar | A bar |
| `progress` without a `value`, for something that takes a while | A bar that moves | The turning sign of the Mac | The turning sign of iOS | A turning circle |
| `section` with `more` | Loads more when the end of the list comes near | The same | When the end is on the screen | The same |
| `image` | A picture as wide as the section | The same | The same | The same |
| `toast`, a short message | At the bottom, for five seconds | The same, since the Mac has nothing for it | The same, since iOS has nothing for it | The snackbar of Material |
| `chart`, with bars or a line | Drawn by the page, with a table for screen readers | Swift Charts | Swift Charts | Drawn by the app, since Android has none |
| [`drawing`](#drawing), with shapes that can be pressed and moved | SVG | `Canvas` of SwiftUI | `Canvas` of SwiftUI | `Canvas` of Compose |
| `button` with `confirm` | A dialog that asks first | An alert that asks first | An alert that asks first | A dialog that asks first |
| What a rule refuses | A line in the form | An alert | An alert | A line in the form, or a message at the bottom |

A screen that's opened from another one is in it, so the program only says what is open. Each device decides how many of them it shows. `close` is what going back does, and `selected` marks the item that's open.

Tabs are in the first screen, and the rest of it is what's in the one that's `selected`. Its title is then what the screen is called, and the title of the screen is the name of the app.

`row` and `spacer` are about places. A row has things next to each other, and a spacer takes what's left. They mean the same everywhere. The other words are `section` and `text`.

The words also work in functions, so a program can make a part of a screen in one.

Some things are only up to the device, and aren't in a recording: how far someone scrolled, which month the calendar shows, and a "no" to a question. Pictures aren't in it either, only their addresses.

`toast('Saved')` is not a part of the screen. A step calls it to say what it did, and `toast('Removed', 'Undo', 'undo')` has a button. It goes away after a moment.

A list with a thousand items takes a while to draw, so a program only says the first of them, and `more` is the click that adds others. It's also the place to ask a server for the next ones.

`fetch` works like in the [playground](../docs/playground.md). The sites that an app may ask are in a file next to it, such as [`meals.sites`](meals.sites). Pictures can only come from those too. The replies are in the recording, so opening one asks nothing again.

`today()` is the date where the device is. What can be entered is made with `input('what', '')`, and `wrong_with(Add)` has what's wrong with the fields of a form.

## Drawing

A program says which shapes there are, and the device draws them and finds out which one someone means:

```
Move := action { x : Number; y : Number }
ball := [50, 50]
pressed := 0
on(Move) { m | ball = [m.x, m.y] }
on('ball') { pressed += 1 }

screen('Ball') {
    section('Field') {
        drawing('A ball in a field', 300, 200) {
            line(0, 100, 300, 100) { color = 'gray' }
            circle(ball.at(0), ball.at(1), 20) {
                label = 'Ball'
                color = 'red'
                press = 'ball'
                drag = { x, y | Move { x = x; y = y } }
            }
        }
    }
}
```

`drawing(label, width, height)` is as wide as the section. Its width and height only say how big a shape is next to the others, so `300, 200` is the same on a phone and on a big screen. Places start at the top left, and shapes that come later are in front.

| Shape | |
| --- | --- |
| `line(x, y, to_x, to_y)` | With a `color`, and how `thick` it is |
| `path([[10, 20], [30, 40]])` | Lines from one point to the next. The same settings as a line |
| `polygon([[0, 0], [20, 0], [10, 15]])` | `color` is what it's filled with, and `outline` the line around it, which can be `thick`. With only an outline, it's empty |
| `circle(x, y, radius)` | The same. The place is its middle |
| `rectangle(x, y, width, height)` | The same, and `corner` makes the corners round |
| `text('Hello', x, y)` | The place is its middle, or its `left` or `right` end with `align`. It has a `size`, 16 if it isn't set, a `color` and a `kind` |
| `group(x, y) { ... }` | Shapes that belong together. Their places start at the one of the group |

**Colors** are `ink`, `paper`, `gray`, `accent`, `red`, `orange`, `yellow`, `green`, `teal`, `blue`, `purple`, `pink` and `brown`, which fit the device and are different in dark mode. `ink` is the color of text, `paper` is what's behind the drawing, and `accent` the color of buttons. One like `#ff8800` is the same everywhere.

**Pressing:** `press` is the name of a click or an action, as in other words. With a group, all of its shapes count. What can't be pressed or moved doesn't get in the way of what's behind it. The `press` of the `drawing` itself is for places where nothing else is, so it's a block that gets the place, such as `press = { x, y | Add { x = x; y = y } }`.

**Moving:** `drag` is a block that gets where the shape would be then, and gives what to do: the name of a click, an action, or `Nil` for nothing. The place is what comes first in the parentheses of the shape, or its first point. While someone moves it, the device shows that by itself. The block only runs at the end, and the next screen has the shape where the program says. So if a rule refuses it, it goes back.

Only what comes out of the block is in the recording, such as `Change_seat {"from":2,"to":5}` in Meals. That's why it's better to say there what the move means than to keep the place, if it means something. Then the recording still fits after the drawing changes.

Places are whole numbers, or whole steps of `grid` in the `drawing`: with `grid = 50`, a shape moves by 50 at a time.

Shapes that can be pressed or moved need a `label`, since some people can't see them. A text is its own, and so is the one in a group. In a browser the arrow keys move a shape, and VoiceOver and TalkBack have actions for it. On a Mac the arrow keys don't do that yet.

## Where the names are from

A word has the name that most others use, if that means the same. These are the ones of [Open UI](https://open-ui.org), which compares design systems for the web, and of React Native, SwiftUI, Jetpack Compose, Flutter and .NET MAUI.

- **The same as in most of them:** `button`, `text`, `switch`, `slider`, `image`, `tab`, `form`, `row`, `spacer`, `calendar`, `progress` and `chart`.
- **`toast`** is the name in Open UI. Compose and Flutter say snackbar, and SwiftUI has none.
- **`select`** is the name in 16 of the 27 systems in Open UI. SwiftUI and .NET MAUI say picker.
- **`section`** is the one of SwiftUI, for things in a list that belong together.
- **`sheet`** is a dialog in Open UI. The ones for phones call it a sheet, and use dialog for a short question.
- **`screen`, `item` and `field`** are ours. A screen can be in another one, an item can be ticked, opened and removed, and `field` is for text, numbers, dates and times.

The others have many more words for places, such as stacks and grids. That's left out on purpose, since it's what differs most between devices.

## What a device has to do

Madi keeps everything that the app knows. [`host.h`](host.h) has the two functions that a device needs. It sends commands to [`playground/live.madi`](../playground/live.madi), and gets lines back:

1. **Show the screen.** It's a line with `screen`, a tab and JSON, where `is` has the word. Screens that are open are in the first one. The last one counts.
2. **Pass on what someone does.** `click`, the time and what's in `does`, `press`, `open`, `remove`, `close`, `more` or `drag`, or `enter`, the time and `box=text`. A switch is `yes` or nothing, a date is like `2026-12-31` and a time like `18:30`. If there's text in `confirm`, ask that first. The `drag` of a shape and the `press` of a `drawing` look like `at 3`, and get the place, as in `at 3 120 80`. That number is only for the last screen. Nothing happens if there's just `done` after it, so a shape goes back then.
3. **Say which day it is.** If the program uses `today()`, the screen has `day` and `zone`. When those aren't the ones of the device, also later on, enter `zone` with how many seconds the clocks are ahead of UTC.
4. **Keep the recording**, `saved.gibo`, and open it the next time. There's nothing else to save.
5. **Carry web requests.** A line with `fetch` has a number, the method, the address, and the headers and body, written like in an address. Send it if it's to a site of the app, and don't follow it to others. Then do a `reply` with the time, the number, and the status with the headers and body below it, or `failed` and why. A recording that's opened later on isn't the one that asked, so it doesn't get the reply. Pictures have the same sites.
6. **Show the `toast`** of the first screen after a step, but not after opening a recording.

If a line starts with `stopped`, the rest of it is what went wrong, or what a rule refused.

## Run it

In a browser, which needs [Emscripten](https://emscripten.org):

```sh
make build PRESET=release
ui/web/build.sh ui/meals.madi site
python3 -m http.server -d site
```

The last line is only one way to serve the folder. Any web server does.

On an iPhone, which needs a Mac with Xcode: open `ui/ios/Apps.xcodeproj`, pick a simulator and press Run. For a real phone, pick your team under Signing & Capabilities first. `ui/ios/test.sh path/to/new/folder` taps through it on a simulator.

On a Mac, `madi run ui/meals.madi` opens a window, see [below](#in-a-window-on-a-mac).

On Android, open `ui/android` in [Android Studio](https://developer.android.com/studio), and press Run. Without it, `cd ui/android && ./gradlew installDebug` puts it on the phone or emulator that's connected. That needs the Android SDK, and gets the rest by itself. `ui/android/test.sh path/to/new/folder` taps through it, on a phone and in the size of a tablet. It clears what the app had saved.

The controls of Android are the ones of [Material 3](https://m3.material.io) in Jetpack Compose, with the colors that someone picked for their phone. The icons in `ui/android` are [Material Symbols](https://github.com/google/material-design-icons) by Google, under the Apache License 2.0.

The recipes are from [TheMealDB](https://www.themealdb.com), with the key that it has for trying things out. An app in a store needs one of its own. The tests don't use that site, but a small website with made-up recipes, [`recipes.madi`](../tests/ui/recipes.madi).

`make test` checks the words, and that a recording from each device still does the same.

## In a window on a Mac

`madi run` opens a window for a program that has a `screen`:

```sh
madi run ui/meals.madi
```

- **It goes on where it was the last time.** Each program has a recording of its own in `~/Library/Application Support/Madi`, which goes by where the file of the program is. File > Start Over begins a new one, and the File menu can also save a recording and open one from another device.
- **Change the program, and the window changes too**, with everything that was done so far. If that doesn't work with the new code, the old one goes on, and the terminal says why.
- **Closing the window ends the program**, and so does Ctrl-C in the terminal.
- **Sites** come from the `.sites` file next to the program, and `--web example.com` adds one. Apps in a window can't have the other options of `madi run`.

The window is a program of its own, `madi-window`, in [`ui/mac`](mac). It's built with Madi if the computer has Swift and the SDK of macOS 15 or later, which come with the command line tools of Apple, so Xcode isn't needed. Without them, Madi is built as always and only can't open windows. The window starts [`window.madi`](window.madi), which runs the app, and has nothing of Madi in it.

What it shares with the iPhone is in [`ui/apple`](apple). `ui/mac/test.sh path/to/new/folder` clicks through Meals. The terminal needs the permissions for Accessibility and Screen Recording for that, in System Settings > Privacy & Security, and the Mac can't be used in the meantime.

## What isn't there

- Fields with several lines, and animation of its own. Colors that the program picks are only in a drawing.
- Drawing with a finger, pictures in a drawing, curves, and zooming. The program only hears where a shape ends up, and not how it got there.
- Pictures from the device, such as its camera, and pictures without a network.
- An error outside of a step, such as one in Madi itself, closes the app on a phone.
- Windows for apps on Linux, and anything on Windows. Nothing here has been tried on that.
- An app for the Mac that can be opened without the terminal. That's also why an app in a window can't send notifications.
- Going through a list with the arrow keys on a Mac.
