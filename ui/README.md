# Apps for the web, iOS and Android

This is an experiment. [`meals.madi`](meals.madi) finds recipes on the web, plans dinners and makes the shopping list, and uses every word there is. It says what's on the screen, and not what it looks like. In a browser it has the controls of the browser, on an iPhone the ones of iOS, and on Android the ones of Android. The program is the same file on all of them, and a [recording](../docs/record-and-replay.md) from one plays on the others.

- [The words](#the-words)
- [Where the names are from](#where-the-names-are-from)
- [What a device has to do](#what-a-device-has-to-do)
- [Run it](#run-it)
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

Most words say what something is for, and the device decides where it goes:

| Word | In a browser | On an iPhone | On Android |
| --- | --- | --- | --- |
| `screen` in another one, such as the details of an item | Next to it, or in its place in a small window. The back button of the browser goes back too | Slides in from the side, and a swipe goes back. On an iPad it's next to it | The same, and the back of Android works too. On a tablet it's next to it |
| `button` of the `screen` | Next to the title | In the bar at the top | The `main` one is above the others at the bottom right, and the rest are in the bar at the top |
| `tab`, for the parts of an app | At the top, or at the bottom of a small window | At the bottom, and at the top on an iPad | At the bottom, and at the side on a tablet |
| `sheet`, for one task | A dialog in the middle, or at the bottom of a small window | Slides up, and can be pulled down to cancel | The same |
| `submit` of its `form` | Below the fields | At the top right of a sheet, and below the fields of a screen | Below the fields, next to Cancel |
| `item` with `done` | A round checkbox | A circle, as in Reminders | A checkbox |
| `item` with `remove` | A button | A swipe | A swipe |
| `select` | A select box | A menu | A menu below the field |
| `field` for a `date` | The date field of the browser | The date picker of iOS | The date picker of Material |
| `field` for a `time` | The time field of the browser | The time picker of iOS | The time picker of Material |
| `field` for a `number` with `min` and `max` | Buttons for one less and one more | A stepper | Buttons for one less and one more |
| `slider` | A slider | A slider | A slider |
| `calendar`, a month where days can be marked | A table with buttons | The calendar of iOS | Drawn by the app, since the one of Material can't mark days |
| `progress` | A bar | A bar | A bar |
| `progress` without a `value`, for something that takes a while | A bar that moves | The turning sign of iOS | A turning circle |
| `section` with `more` | Loads more when the end of the list comes near | When the end is on the screen | The same |
| `image` | A picture as wide as the section | The same | The same |
| `toast`, a short message | At the bottom, for five seconds | The same, since iOS has nothing for it | The snackbar of Material |
| `chart`, with bars or a line | Drawn by the page, with a table for screen readers | Swift Charts | Drawn by the app, since Android has none |
| `button` with `confirm` | A dialog that asks first | An alert that asks first | A dialog that asks first |
| What a rule refuses | A line in the form | An alert | A line in the form, or a message at the bottom |

A screen that's opened from another one is in it, so the program only says what is open. Each device decides how many of them it shows. `close` is what going back does, and `selected` marks the item that's open.

Tabs are in the first screen, and the rest of it is what's in the one that's `selected`. Its title is then what the screen is called, and the title of the screen is the name of the app.

`row` and `spacer` are about places. A row has things next to each other, and a spacer takes what's left. They mean the same everywhere. The other words are `section` and `text`.

The words also work in functions, so a program can make a part of a screen in one.

Some things are only up to the device, and aren't in a recording: how far someone scrolled, which month the calendar shows, and a "no" to a question. Pictures aren't in it either, only their addresses.

`toast('Saved')` is not a part of the screen. A step calls it to say what it did, and `toast('Removed', 'Undo', 'undo')` has a button. It goes away after a moment.

A list with a thousand items takes a while to draw, so a program only says the first of them, and `more` is the click that adds others. It's also the place to ask a server for the next ones.

`fetch` works like in the [playground](../docs/playground.md). The sites that an app may ask are in a file next to it, such as [`meals.sites`](meals.sites). Pictures can only come from those too. The replies are in the recording, so opening one asks nothing again.

`today()` is the date where the device is. What can be entered is made with `input('what', '')`, and `wrong_with(Add)` has what's wrong with the fields of a form.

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
2. **Pass on what someone does.** `click`, the time and what's in `does`, `press`, `open`, `remove`, `close` or `more`, or `enter`, the time and `box=text`. A switch is `yes` or nothing, a date is like `2026-12-31` and a time like `18:30`. If there's text in `confirm`, ask that first.
3. **Say which day it is.** If the program uses `today()`, the screen has `day` and `zone`. When those aren't the ones of the device, also later on, enter `zone` with how many seconds the clocks are ahead of UTC.
4. **Keep the recording**, `saved.gibo`, and open it the next time. There's nothing else to save.
5. **Carry web requests.** A line with `fetch` has a number, the method, the address, and the headers and body, written like in an address. Send it if it's to a site of the app, and don't follow it to others. Then do a `reply` with the time, the number, and the status with the headers and body below it, or `failed` and why. A recording that's opened later on isn't the one that asked, so it doesn't get the reply. Pictures have the same sites.
6. **Show the `toast`** of the first screen after a step, but not after opening a recording.

If a line starts with `stopped`, the rest of it is what went wrong, or what a rule refused.

## Run it

In a browser, which needs [Emscripten](https://emscripten.org) and Python 3:

```sh
ui/web/build.sh ui/meals.madi site
python3 -m http.server -d site
```

On an iPhone, which needs a Mac with Xcode: open `ui/ios/Apps.xcodeproj`, pick a simulator and press Run. For a real phone, pick your team under Signing & Capabilities first. `ui/ios/test.sh path/to/new/folder` taps through it on a simulator.

On Android, open `ui/android` in [Android Studio](https://developer.android.com/studio), and press Run. Without it, `cd ui/android && ./gradlew installDebug` puts it on the phone or emulator that's connected. That needs the Android SDK, and gets the rest by itself. `ui/android/test.sh path/to/new/folder` taps through it, on a phone and in the size of a tablet. It clears what the app had saved.

The controls of Android are the ones of [Material 3](https://m3.material.io) in Jetpack Compose, with the colors that someone picked for their phone. The icons in `ui/android` are [Material Symbols](https://github.com/google/material-design-icons) by Google, under the Apache License 2.0.

The recipes are from [TheMealDB](https://www.themealdb.com), with the key that it has for trying things out. An app in a store needs one of its own. The tests don't use that site, but a small server with made-up recipes, [`recipes.py`](../tests/ui/recipes.py).

`make test` checks the words, and that a recording from each device still does the same.

## What isn't there

- Fields with several lines, animation of its own, and colors that the program picks.
- Pictures from the device, such as its camera, and pictures without a network.
- An error outside of a step, such as one in Madi itself, closes the app on a phone.
- Windows. Nothing here has been tried on it.
