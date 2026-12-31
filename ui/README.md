# Apps for the web, iOS and Android

This is an experiment. [`groceries.madi`](groceries.madi) is a shopping list and [`habits.madi`](habits.madi) a habit tracker. They say what's on the screen, and not what it looks like. In a browser it has the controls of the browser, on an iPhone the ones of iOS, and on Android the ones of Android. Each program is the same file on all of them, and a [recording](../docs/record-and-replay.md) from one plays on the others.

- [The words](#the-words)
- [Where the names are from](#where-the-names-are-from)
- [What a device has to do](#what-a-device-has-to-do)
- [Run it](#run-it)
- [What isn't there](#what-isnt-there)

## The words

They're in [`languages/app.madi`](languages/app.madi), with everything they can have. It's a [small language](../docs/languages.md), so a word in the wrong place is an error before any device sees it.

```
screen('Groceries') {
    button('Add', 'new') { kind = 'main' }
    section('Dairy') {
        item('1', 'Oat milk') { done = True; press = Tick { id = '1' }; open = 'open=1' }
    }
    if(opened != '') { screen('Oat milk', 'back') { ... } }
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
| `field` for a `number` with `min` and `max` | Buttons for one less and one more | A stepper | Buttons for one less and one more |
| `calendar`, a month where days can be marked | A table with buttons | The calendar of iOS | Drawn by the app, since the one of Material can't mark days |
| `progress` | A bar | A bar | A bar |
| `chart`, with bars or a line | Drawn by the page, with a table for screen readers | Swift Charts | Drawn by the app, since Android has none |
| `button` with `confirm` | A dialog that asks first | An alert that asks first | A dialog that asks first |
| What a rule refuses | A line in the form | An alert | A line in the form, or a message at the bottom |

A screen that's opened from another one is in it, so the program only says what is open. Each device decides how many of them it shows. `close` is what going back does, and `selected` marks the item that's open.

Tabs are in the first screen, and the rest of it is what's in the one that's `selected`. Its title is then what the screen is called, and the title of the screen is the name of the app.

`row` and `spacer` are about places. A row has things next to each other, and a spacer takes what's left. They mean the same everywhere. The other words are `section` and `text`.

The words also work in functions, so a program can make a part of a screen in one.

Some things are only up to the device, and aren't in a recording: how far someone scrolled, which month the calendar shows, and a "no" to a question.

`today()` is the date where the device is. What can be entered is made with `input('what', '')`, and `wrong_with(Add)` has what's wrong with the fields of a form.

## Where the names are from

A word has the name that most others use, if that means the same. These are the ones of [Open UI](https://open-ui.org), which compares design systems for the web, and of React Native, SwiftUI, Jetpack Compose, Flutter and .NET MAUI.

- **The same as in most of them:** `button`, `text`, `switch`, `tab`, `form`, `row`, `spacer`, `calendar`, `progress` and `chart`.
- **`select`** is the name in 16 of the 27 systems in Open UI. SwiftUI and .NET MAUI say picker.
- **`section`** is the one of SwiftUI, for things in a list that belong together.
- **`sheet`** is a dialog in Open UI. The ones for phones call it a sheet, and use dialog for a short question.
- **`screen`, `item` and `field`** are ours. A screen can be in another one, an item can be ticked, opened and removed, and `field` is for text, numbers and dates.

The others have many more words for places, such as stacks and grids. That's left out on purpose, since it's what differs most between devices.

## What a device has to do

Madi keeps everything that the app knows. [`host.h`](host.h) has the two functions that a device needs. It sends commands to [`playground/live.madi`](../playground/live.madi), and gets lines back:

1. **Show the screen.** It's a line with `screen`, a tab and JSON, where `is` has the word. Screens that are open are in the first one. The last one counts.
2. **Pass on what someone does.** `click`, the time and what's in `does`, `press`, `open`, `remove` or `close`, or `enter`, the time and `box=text`. A switch is `yes` or nothing, and a date is like `2026-12-31`. If there's text in `confirm`, ask that first.
3. **Say which day it is.** If the program uses `today()`, the screen has `day` and `zone`. When those aren't the ones of the device, also later on, enter `zone` with how many seconds the clocks are ahead of UTC.
4. **Keep the recording**, `saved.gibo`, and open it the next time. There's nothing else to save.

If a line starts with `stopped`, the rest of it is what went wrong, or what a rule refused.

## Run it

In a browser, which needs [Emscripten](https://emscripten.org) and Python 3:

```sh
ui/web/build.sh ui/groceries.madi site
python3 -m http.server -d site
```

On an iPhone, which needs a Mac with Xcode: open `ui/ios/Apps.xcodeproj`, pick Groceries or Habits and a simulator and press Run. For a real phone, pick your team under Signing & Capabilities first. `ui/ios/test.sh path/to/new/folder Habits` taps through one on a simulator.

On Android, open `ui/android` in [Android Studio](https://developer.android.com/studio), pick `groceriesDebug` or `habitsDebug` under Build Variants, and press Run. Without it, `cd ui/android && ./gradlew installHabitsDebug` puts one on the phone or emulator that's connected. That needs the Android SDK, and gets the rest by itself. `ui/android/test.sh path/to/new/folder Habits` taps through one, on a phone and in the size of a tablet. It clears what that app had saved.

The controls of Android are the ones of [Material 3](https://m3.material.io) in Jetpack Compose, with the colors that someone picked for their phone. The icons in `ui/android` are [Material Symbols](https://github.com/google/material-design-icons) by Google, under the Apache License 2.0.

`make test` checks the words, and that a recording from each device still does the same.

## What isn't there

- Pictures, sliders, times, short messages that go away, a sign that something is loading, very long lists, animation of its own, and colors that the program picks.
- Web requests. The playground has them, and a device would have to carry them the same way.
- An error outside of a step, such as one in Madi itself, closes the app on a phone.
- Windows. Nothing here has been tried on it.
