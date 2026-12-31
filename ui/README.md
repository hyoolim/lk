# One app, on the web and on iOS

This is an experiment. [`groceries.madi`](groceries.madi) is a shopping list that says what's on the screen, and not what it looks like. In a browser it has the controls of the browser, and on an iPhone the ones of iOS. The program is the same file on both, and a [recording](../docs/record-and-replay.md) from one plays on the other.

- [The words](#the-words)
- [What a device has to do](#what-a-device-has-to-do)
- [Run it](#run-it)
- [What isn't there](#what-isnt-there)

## The words

They're in [`languages/app.madi`](languages/app.madi), with everything they can have. It's a [small language](../docs/languages.md), so a word in the wrong place is an error before any device sees it.

```
screen('Groceries') {
    button('Add', 'new') { kind = 'main' }
    group('Dairy') {
        item('1', 'Oat milk') { done = True; press = Tick { id = '1' }; open = 'open=1' }
    }
    if(opened != '') { screen('Oat milk', 'back') { ... } }
}
```

Most words say what something is for, and the device decides where it goes:

| Word | In a browser | On an iPhone |
| --- | --- | --- |
| `screen` in another one, such as the details of an item | Next to it, or in its place in a small window. The back button of the browser goes back too | Slides in from the side, and a swipe goes back. On an iPad it's next to it |
| `button` of the `screen` | Next to the title | In the bar at the top |
| `sheet`, for one task | A dialog in the middle, or at the bottom of a small window | Slides up, and can be pulled down to cancel |
| `submit` of its `form` | Below the fields | At the top right of a sheet, and below the fields of a screen |
| `item` with `done` | A round checkbox | A circle, as in Reminders |
| `item` with `remove` | A button | A swipe |
| `choice` | A select box | A menu |
| What a rule refuses | A line in the form | An alert |

A screen that's opened from another one is in it, so the program only says what is open. Each device decides how many of them it shows. `close` is what going back does, and `chosen` marks the item that's open.

`row` and `space` are about places. A row has things next to each other, and a space takes what's left. They mean the same everywhere. The other words are `group`, `field` and `text`.

What can be entered is made with `input('what', '')`, and `wrong_with(Add)` has what's wrong with the fields of a form.

## What a device has to do

Madi keeps everything that the app knows. [`host.h`](host.h) has the two functions that a device needs. It sends commands to [`playground/live.madi`](../playground/live.madi), and gets lines back:

1. **Show the screen.** It's a line with `screen`, a tab and JSON, where `is` has the word. Screens that are open are in the first one. The last one counts.
2. **Pass on what someone does.** `click`, the time and what's in `does`, `press`, `open`, `remove` or `close`, or `enter`, the time and `box=text`. A switch is `yes` or nothing.
3. **Keep the recording**, `saved.gibo`, and open it the next time. There's nothing else to save.

If a line starts with `stopped`, the rest of it is what went wrong, or what a rule refused.

## Run it

In a browser, which needs [Emscripten](https://emscripten.org) and Python 3:

```sh
ui/web/build.sh ui/groceries.madi site
python3 -m http.server -d site
```

On an iPhone, which needs a Mac with Xcode: open `ui/ios/Groceries.xcodeproj`, pick a simulator and press Run. For a real phone, pick your team under Signing & Capabilities first. `ui/ios/test.sh path/to/new/folder` taps through it on a simulator.

`make test` checks the words, and that a recording from each device still does the same.

## What isn't there

- Tabs, long lists, pictures, animation of its own, and colors that the program picks.
- Web requests. The playground has them, and a device would have to carry them the same way.
- An error outside of a step, such as one in Madi itself, closes the app on a phone.
- Windows. Nothing here has been tried on it.
