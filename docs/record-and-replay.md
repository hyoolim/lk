# Record and replay

Madi can save everything that reaches a program from outside, and run it again with the same clicks. The code can be different the second time, so you can change a rule and see what the same clicks do now.

- [Which command answers what](#which-command-answers-what)
- [From the command line](#from-the-command-line)
- [Words in a recorded program](#words-in-a-recorded-program)
- [Actions](#actions)
- [When actions change](#when-actions-change)
- [Rules that always hold](#rules-that-always-hold)
- [Web requests](#web-requests)
- [A database](#a-database)
- [Other services](#other-services)
- [What makes a replay the same](#what-makes-a-replay-the-same)
- [The recording](#the-recording)
- [When a replay stops](#when-a-replay-stops)
- [Changing the code while it runs](#changing-the-code-while-it-runs)
- [A past as a value](#a-past-as-a-value)
- [Many recordings](#many-recordings)
- [One module](#one-module)
- [From Madi](#from-madi)

## Which command answers what

You rarely need a program of your own to look into a recording:

| Question | Command |
| --- | --- |
| What happened, and where did a rule break? | `madi show bug.gibo` |
| When did a variable change, and to what? | `madi show bug.gibo total`, or `shop.fx.rates` for one in `shop/fx` |
| What is it at the end, all of it? | `madi show bug.gibo total --last` |
| Why did that step do this? | `madi show bug.gibo 41` |
| Does my fix work? | `madi replay --rules stop bug.gibo shop.madi` |
| And if it asks another service for something new? | `madi replay bug.gibo shop.madi --similar`, or [`--reply`](#replies-that-are-not-in-the-recording) |
| The recording is long. Can it only do the steps that matter? | `madi replay bug.gibo shop.madi --from 41` |
| What is a variable with my fix? | `madi show bug.gibo total shop.madi`, with the same options |
| What's different with other code in many recordings? | `madi compare` for [a module](#one-module), or [`Replay.open`](#a-past-as-a-value) in a program |

## From the command line

Here a click is a word you type. This is `shop.madi`:

```
latte := 5
total := 0

on('latte') { total += latte; print('$', total) }
on('luck')  { total -= random(6); print('$', total) }
```

```sh
madi run shop.madi               # runs it without saving anything
madi record shop.madi            # writes shop.gibo, or shop-2.gibo if that exists
madi replay shop.gibo            # runs the code in the recording, and checks that it does the same
madi replay shop.gibo shop.madi  # runs your changed code with the recorded clicks
```

While it runs, type `latte` or `luck` and press Enter. Ctrl-D stops. With `madi record`, each click is saved before it runs, so one that crashes the program is in the recording too.

If you save a change to `shop.madi` while recording, the next click uses it. The change is in the recording as a step of its own. See [Changing the code while it runs](#changing-the-code-while-it-runs).

`madi run` takes the same options, apart from `--last`, and does the same with [rules](#what-a-broken-rule-does). It's for a program that's done, or for a script that only wants the output. If something goes wrong there, only a recording can show why. A program that has no `on`, `every` or rules runs like with `madi shop.madi`. One with [screens](https://github.com/hyoolim/madi/blob/main/ui/README.md#in-a-window-on-a-mac) opens in a window on a Mac, and that does save what happens.

What the program prints goes to the standard output. Everything else, such as `[latte]` during a replay, goes to the standard error.

The files are named after gibo, the record of a game of baduk.

### Only the last minutes

A program that runs for days makes a long recording. With `--last`, only the end of it is kept, so you can always record and look at what just happened:

```sh
madi record --last 5 shop.madi   # the last 5 minutes, and up to 10
```

The recording then starts with [what the program was like](#going-on-from-a-saved-state) at some moment, instead of its start. Every 5 minutes Madi saves that again with the next step, and leaves out what's more than one part back. `madi replay` and `madi show` work as usual, and `Replay.open` too.

What's different:

- With other code, `madi replay shop.gibo shop.madi` goes on from the same moment, as if you had [changed the code while it ran](#changing-the-code-while-it-runs). A mistake that happened before that moment stays in the variables.
- Only the version of Madi that made it can replay it.
- The program can't use `past`, and `madi try` doesn't take the recording, since both need the start. [`madi shorten`](try.md#a-recording-you-already-have) does, but only with the code that's in it.
- It doesn't work with `--secret`.
- While something waits, such as `sleep`, the moment can't be saved. Then Madi says so, and keeps more until it can.

## What each variable was

`madi show` runs a program and prints the part of it that ran, with the values behind each line. It works for any program, not only for recorded ones:

```madi search.madi
find := { key : Integer, list : List |
    low := 0
    high := list.size - 1

    while(low <= high) {
        mid := (low + high) // 2

        if(list.at(mid) == key) {
            return(mid)
        } else if(list.at(mid) < key) {
            low = mid + 1
        } else {
            high = mid - 1
        }
    }
    Nil
}
print(find(7, [1, 3, 4, 7, 9]))
```

```console
$ madi show search.madi
3
 1  find := { key : Integer, list : List |   # key = 7, list = [1, 3, 4, 7, 9] => 3
 2      low := 0                             # low = 0
 3      high := list.size - 1                # high = 4, list = [1, 3, 4, 7, 9]
 4
 5      while(low <= high) {                 # low = 0 | 3, high = 4
 6          mid := (low + high) // 2         # mid = 2 | 3, low = 0 | 3, high = 4
 7
 8          if(list.at(mid) == key) {        # mid = 2 | 3, list = [1, 3, 4, 7, 9], key = 7
 9              return(mid)                  # mid = · | 3
10          } else if(list.at(mid) < key) {  # mid = 2 | ·, list = [1, 3, 4, 7, 9], key = 7
11              low = mid + 1                # low = 3 | ·, mid = 2 | ·
12          } else {
13              high = mid - 1
14          }
15      }
16      Nil
17  }
```

`low = 0 | 3` has a column for each time through the loop, and `·` is a time when that line didn't run. Outside of a loop, `n = 1 → 2` is a line that changed it. `=> 3` is what came out. Of more than 10 times, the first and the last ones are there.

For a recording, `madi show` lists the steps, with the ones that were refused or broke a rule. With a number, it shows what ran in that step:

```sh
madi show shop.gibo              # the steps
madi show shop.gibo 2            # what the second one did
madi show shop.gibo 2 shop.madi  # what it does with your changed code
madi show shop.gibo total        # one variable over all steps
```

With the name of a variable, it's what that was after each step, so you see where it went wrong:

```
$ madi show shop.gibo total
0  the start    total = 0
1  click latte  total = 0 → 5
2  click luck   total = 5 → 1
```

Long values are cut there. `--last` prints all of what it is at the end, with a line for each item of a list or map, so you can search in it:

```
$ madi show shop.gibo shop.fx.rates --last
EUR = 1
PLN = 4.25
$ madi show shop.gibo shop.orders.orders --last | grep 1042
```

A name needs all of its parts, and the error says which one you may mean. The name of a module, such as `shop.fx`, lists what it has.

Madi does all steps again to find that out. If that takes more than a second, it saves [what the program is like](#going-on-from-a-saved-state) every now and then on the way, and the next `madi show` of this recording goes on from there. `madi replay --from` and `Replay.open` do the same. So only the first one of a long recording takes long. Changed code has states of its own, also with `--reply`, `--similar` and `--from`, so a second question about the same fix is quick too. Steps before `--from` and before the first made-up reply share theirs. These states are in `~/.cache/madi/states`, or in the folder that `XDG_CACHE_HOME` says, where only you can read them. Madi deletes them after 30 days, and so can you at any time. The recording itself stays as it is. Programs with secrets or a database don't have them.

A step that's refused is shown inside too, so you can see why. It leaves the variables as they were. [`inside`](#a-past-as-a-value) gives the same in Madi.

[VS Code](editors.md#vs-code) shows them behind the code while you change it.

Only values that are there already are shown, so looking never changes what a program does. See [Known limits](limits.md#what-madi-show-leaves-out) for what it leaves out.

## Words in a recorded program

The program runs in a [sealed world](scopes.md#sealed-worlds) with `Core` and these words:

| Word | What it does |
| --- | --- |
| `on('name') { ... }` | What to do for a click. A second `on` for the same name replaces the first |
| `on('name') { text \| ... }` | For a click with text, such as `remove=12`, which passes `'12'` |
| `on(Type) { value \| ... }` | What to do for an [action](#actions) |
| `formerly(name) { ... }` | What a step in an older recording is now. See [When actions change](#when-actions-change) |
| `every(time) { ... }` | What to do again and again, as in `every(3.s)`. A number is in seconds |
| `always(name) { ... }`, `never`, `eventually` | [What has to be true](#rules-that-always-hold) after every step |
| `sleep(time)` | Waits, and lets [others go on](language.md#doing-more-than-one-thing-at-once). Clicks can come in the meantime |
| `within(time, ~call)` | [Gives up](language.md#the-first-one-or-not-too-long) on a call that takes longer, by the times of the steps |
| `now` | When the current step happened, in seconds. It doesn't change during a step |
| `random(limit)` | A whole number from 0 up to, but not including, the limit |
| `use('shop')` | Gives a [module](#more-than-one-file) |
| `isolate('shop')` | Gives one that [runs on another core](#more-than-one-file) |
| `write(...)`, `print(...)` | Print |

There's nothing else, so the program can't read a file or ask for the real time.

## More than one file

A recorded program can have [modules](language.md#files-and-libraries) like any other, and the recording has all of their files. A module asks for the words above that it uses, except for `write`, `print` and `use`:

```madi app/cart/lines.madi
needs(on)
lines := []
Add := action { tea : String; count : Integer.from(1) }
on(Add) { a | lines.push!(a.tea); print(cost(a), ' for ', a.tea) }
```

```madi app/cart/prices.madi
cost := { a | a.count * 4 }
```

```madi app/main.madi
cart := use('cart')
always('a small cart') { cart.lines.size < 3 }
on('look') { print(cart.lines) }
```

`madi run app` runs it, and `record`, `try` and `check` take the folder too. In `madi show app.gibo cart.lines`, a name of a module has the module in front.

- **The variables of modules are recorded like others.** A refused step puts them back, and a rule can look at them.
- **The path has to be written out,** as in `use('cart')`. Madi looks for those before the program starts, to put the files in the recording.
- **It can't give a module other words,** as in `use('cart') { now = 5 }`.
- **Only `main.madi` is at the top of the folder,** since other files there would share its names. Everything else goes in modules.
- **Two modules that need each other** aren't possible, as [everywhere](language.md#files-and-libraries). One can hand the other a function instead.

`isolate('prices', 4)` runs a module on [other cores](language.md#several-cores), for something that takes long. There it can only work something out from what it's given, so every replay does it again and gets the same, and nothing about it has to be in the recording:

- It can't keep variables between calls, also as a single copy, and it can't print or ask for words such as `now` or `fetch`.
- A step is over once its isolates are done, so they can use all cores, but the next click waits for them.
- What they give comes in the order of the calls and not of who was faster. So `race` gives the first call that was started.
- After a change to the module, a replay runs the new code, as with `use`.

## Actions

A click only has a name. An action says what someone meant by it, as a record. Declare its type with `action`, which works like [`type`](types.md#records):

```
Add := action { what : String; cents : Integer }
total := 0

on(Add) { a | total += a.cents; print(a.what, ': ', total) }
```

While recording, type its name and the fields in JSON, such as `Add {"what": "Tea", "cents": 450}`. For one without fields, the name is enough. The recording has the same line, so it still makes sense if the page or the buttons change. If the type gets a new field later, old actions get its default.

Everything that reaches a program from outside is an `Input`. There are two kinds:

| Kind | What it is | In a changed [past](#a-past-as-a-value) |
| --- | --- | --- |
| `Action` | What someone chose to do | Can be left out or added |
| `Answer` | What the world replied to something the program asked, such as a `Web.Reply` | Stays with its question. If the program asks something new, there's none |

`value.is?(Input)`, `is?(Action)` and `is?(Answer)` tell which one it is. The time and random numbers aren't values of their own. They follow from the time of a step and the seed, which the recording has.

## When actions change

A new field with a default needs nothing. For everything else, `formerly` says once what the old name is now, and recordings from before follow it. The block gets the old fields as `old`:

| What changed | Rule |
| --- | --- |
| `Add` is called `Buy` now | `formerly('Add') { Buy }` |
| The field `price` is called `cost` | `formerly('price') { cost }` [in the action](types.md#fields-with-another-name), or `formerly('Add') { old \| old.cost := old.price; Add }` |
| Dollars became cents | `formerly('Add') { old \| old.cents := old.dollars * 100; Add }` |
| A click became an action | `formerly('clear') { Clear }` |
| A click with text, such as `delete=12`, did too | `formerly('delete') { id \| Delete { id = id } }` |
| A click has another name | `formerly('buy') { 'order' }` |
| It doesn't exist anymore | `formerly('Log') { [] }` |

- Giving a type fills it with the fields of `old` that have the same names. The others get their default. You can also make the action yourself, as with `Delete`.
- `old` has what's in the recording: text, numbers, lists and so on. A type that's written as text, such as a date, is still text there.
- As anywhere, `:=` makes a new field, and `=` changes one that's there.
- For a click, the block gets the text after `=`.
- Variables, `now` and `random` have the values of that moment.

This works in `madi replay old.gibo new.madi`, and for `with_code` of a [past](#a-past-as-a-value). The recording itself stays as it was. `run.with_code(text).steps` shows the steps as they are now.

**Leave old rules in, and add new ones below them.** A recording has the code it was made with, so Madi knows which rules came later. A recording from three versions ago follows three rules, and one from yesterday maybe none. Only the number of rules for each name counts, so you can still correct a rule or point it to a newer type.

If a rule can't give an action, the replay stops at that step and says why. It never leaves one out on its own.

## Rules that always hold

A program can say what must be true, whatever happens:

```madi shop.madi
stock := 1
charges := 0
order := 'open'

on('buy') { stock -= 1; print(stock, ' left') }

always('stock stays at 0 or more') { stock >= 0 }
never('charged twice') { charges > 1 }
eventually('order is ready') { order == 'ready' }
```

```console
$ printf 'buy\nbuy\n' | madi run --rules mark shop.madi
0 left
-1 left
```

The second `buy` breaks the first rule.

| Word | Checked | Broken when the block gives |
| --- | --- | --- |
| `always(name) { ... }` | After the start, every step and every timer | `False` |
| `never(name) { ... }` | At the same moments | `True` |
| `eventually(name) { ... }` | At the same moments | `False` every time, once the session has ended |

- An `always` inside of a `type` is [about its fields](types.md#rules-between-fields) instead.
- Name `always` after what's right, as in a [type](types.md#rules-between-fields), and `eventually` after what should happen. Only `never` is named after what goes wrong, as in `never('charged twice')`.
- The block has to give `True` or `False`, and should only look at things. It can't use `past` or `fetch`.
- A rule breaks at the step where it stops being true. It counts again after it was true in between.
- After a step that changed nothing, such as one that only prints, the rules still say the same, so Madi doesn't run them again. That's also so for most jobs that change something back in the end, such as `busy?`. That's except for those that use `now`, which it always checks.
- In a session that's still going on, `eventually` is only "not yet".
- A second rule with the same name replaces the first.
- An `always` or `never` with arguments, as in `{ n : Integer | ... }`, is about any values and isn't checked here. That and random clicks are what [`madi try`](try.md) is for.
- [`madi shorten`](try.md#a-recording-you-already-have) leaves out the steps that a broken rule or an error doesn't need.

### What a broken rule does

The rule doesn't say that. It depends on how you run the program, with `--rules`:

| | |
| --- | --- |
| `refuse` | The step is undone, as if nobody had clicked. `madi run` and `madi record` do this unless you say something else |
| `mark` | Says which rule broke, and goes on. `madi replay` does this unless you say something else |
| `stop` | Ends with exit status 1. This is for tests, and also counts an `eventually` that didn't happen |

```sh
madi replay shop.gibo shop.madi                # Broken rule: stock stays at 0 or more
                                           # A rule broke, first at click 2 of 4: 'buy': stock stays at 0 or more
madi replay --rules stop shop.gibo shop.madi   # stops there
```

So after you change the code, a replay shows the first old click that breaks a rule.

### What can't be undone

A refused step leaves nothing behind:

- **Requests:** in a program with rules, they wait until the step is over and the rules are checked. Those of a refused step are never sent. The same goes for what it prints.
- **Everything else:** Madi puts it back to how it was. For that it keeps a copy of what changed every 16 steps, and runs the few steps since then again, without sending or printing anything. With `--web`, it runs all the steps before it again, which takes longer in a long session.

Only what someone does can be refused. A timer or a [reply](#web-requests) that breaks a rule still counts, and `madi record` says so. The server has already done its part then, and a program that didn't know about it would be wrong. The same goes for an earlier request whose reply is still to come when a later click is refused.

If the start breaks a rule, `madi record` doesn't go on. Neither does it use changed code that breaks one.

A refused click stays in the recording, with the rule below it. A replay tries it again. If the changed code is fine with it, it happens this time.

## Web requests

A recorded program can't use the web unless you name the sites it may reach:

```sh
madi record --web api.example.com shop.madi
```

It gets `fetch` then. The reply comes later. Either the code waits for it, or what to do with it goes in a block:

```
on('rates') {
    fetch('https://api.example.com/rates') { reply |
        print(reply.ok? ? reply.body ! 'No rates today')
    }
}

on('both') {
    euro := ~fetch('https://api.example.com/euro')
    yen := ~fetch('https://api.example.com/yen')
    print(euro.body, ' ', yen.body)
}
```

The [`~`](language.md#doing-more-than-one-thing-at-once) starts the second request without waiting for the first.

| Word | What it does |
| --- | --- |
| `fetch(address)` | Asks for an address, waits, and gives the reply. Other clicks can come in the meantime |
| `fetch(address) { reply \| ... }` | Asks for an address, and runs the block when the reply is there. `now` and `random` in the block belong to the reply |
| `fetch(Request { ... })` | Both also work with a method, headers or a body. [Web](library.md#web) lists what a `Request` and a `Reply` have |
| `stream(address) { event \| ... }` | Runs the block with each part of a reply [while it still comes](library.md#replies-bit-by-bit), waits for the end, and gives the reply. It takes a `Request` too. Other clicks can come between two parts |
| `AI` | [AI models](library.md#ai), with the requests and replies in the recording |
| `Mail` | [Mail](library.md#mail), for `--web smtp://mail.example.com`. It goes out once the step is over, and only if that was fine |
| `encode(text)` | Text the way it has to be in an address, as in `'?q=' ++ encode(search.text)` |
| `secret('NAME')` | A [Secret](library.md#secret), which stands for a password or token |

The block also runs if something goes wrong, with what it was in `reply.problem`. Replies run in the order in which they arrive, which can be another one than that of the requests. Requests can't be made while drawing, in an `after` or `page`.

`--web` can be used more than once. It means `https` on the usual port, unless you write something like `http://localhost:8080`. A request or redirect to any other site is refused. At Ctrl-D, `madi record` waits for the replies that are still on their way, but sends nothing new.

**In a replay, nothing is sent.** A request gets the reply that's in the recording, so nothing is bought twice, and it works without a network.

| Changed code | What happens |
| --- | --- |
| Asks for the same thing | It gets the saved reply, also if it asks earlier or later than before |
| Doesn't ask anymore | The reply is left out |
| Asks for something else, or more often | The replay stops, since there's no saved reply. You can [say what it gets](#replies-that-are-not-in-the-recording) |

### Replies that are not in the recording

A fix often asks for something that nobody asked for back then. There are two ways to go on anyway, and neither sends anything:

```sh
madi replay bug.gibo shop.madi --similar
madi replay bug.gibo shop.madi --reply 'GET https://bank.example.com/status/* 200 {"paid": true}'
```

- `--similar` is for a request to the same address that sends something else, such as another amount. It gets the saved reply of the closest one that nothing else asked for, when that arrived.
- `--reply` is a reply that you make up: the address, the status and the text. The method can be in front, and a `*` in the address stands for anything. `failed` instead of the status is a request that got no reply, as in `'https://bank.example.com/* failed no connection'`. It arrives at once.
- With several for the same address, the second request gets the second one, and so on. The last one is for all after it.

The replay says each time that a request got one of these. What comes after is only as true as the replies are, and a program that checks an order number in them may need one that fits. For that, use [`suppose`](#a-past-as-a-value) with a block, which gets the request.

### Only the steps that matter

With `--from 41`, the changed code runs from step 41 on, and the steps before it stay as they were, as if you had [changed the code](#changing-the-code-while-it-runs) just then. If there's a saved state, Madi goes on from that, so this takes seconds even for a recording of weeks:

```sh
madi replay bug.gibo shop.madi --from 41 --similar
madi show bug.gibo total shop.madi --from 41 --similar
```

- What already went wrong before that step stays in the variables. So take the step where it began, or an earlier one.
- Code that waits since before that step, such as for a reply, is still the recorded one. So take the step that sent the request, and not the one with its reply. The replay says so if a reply goes to older code.

At the end, replay once without `--from`.

### Secrets

Put a password or token in the environment, and pass its name:

```sh
SHOP_KEY=... madi record --web api.example.com --secret SHOP_KEY shop.madi
```

```
fetch(Request {
    url = 'https://api.example.com/orders'
    headers = [['Authorization', 'Bearer ' ++ secret('SHOP_KEY')]]
}) { reply | print(reply.body) }
```

`secret` returns a [`Secret`](library.md#secret). The program and the recording only get its name, and wherever it's put into text it's written as `{secret:SHOP_KEY}`. The value takes its place when the request leaves, and is taken out again if it's in the reply or in something you type. A replay doesn't need it.

`--secret` says which secrets the program gets. Their values come from the environment or from files, so the same program can run with other ones:

```sh
madi record --web api.example.com --secret SHOP_KEY --secrets staging.env shop.madi
```

A file has lines such as `SHOP_KEY=value`, and `#` in front of comments. `--secrets` can be used more than once. The last file that has a name wins, and the environment is used for names that aren't in any of them. Keep these files out of git.

- For a user and a password write `Request { ... }.login('jo', secret('SHOP_KEY'))`, and for Amazon `.aws(...)`, see [Logins and signatures](library.md#logins-and-signatures). Google and Apple take [a token](library.md#tokens-for-google-and-apple) from `secret('GOOGLE_KEY').jwt(...)`. The recording only has how it was signed.
- With more than one site, say which one it's for: `--secret SHOP_KEY@api.example.com`. It isn't sent to others.
- `Authorization`, `Cookie`, `X-Api-Key` and similar headers have to use `secret`. So do parts of an address such as `token=` and `api_key=`.
- A secret in a [stream](library.md#replies-bit-by-bit) is taken out of every part. What a stream `expects` can't have a `Secret` in it.
- Cookies that a server sets are left out of replies.
- A visitor of a [website](websites.md) can type `{secret:SHOP_KEY}` too, and that stays what it is. What `secret` gives ends in something that nobody can guess, as in `{secret:SHOP_KEY-5f0c9a3be17d2846}`, which is another one in each recording. Madi takes that off before a page or anything else goes to a visitor, and when it prints.

#### Secrets in a reply

A server can also send a new token, for example after a login. Declare the reply as a [type](types.md#records) with a `Secret` in it, and give that to the request:

```
Login := type { access_token : Secret; name : String }

on('login') {
    fetch(Request { url = 'https://api.example.com/login'; expects = Login }) { reply |
        reply.ok? ? {
            login := JSON.read(reply.body, Login)
            fetch(Request {
                url = 'https://api.example.com/orders'
                headers = [['Authorization', 'Bearer ' ++ login.access_token]]
            }) { r | print(r.body) }
        } ! { print(reply.problem ?? 'Wrong password') }
    }
}
```

The token is replaced by something like `{secret:reply-1-1}` before the program gets the reply and before it's saved, everywhere it's in the reply.

- The secret can go back to the site it came from. For others, name them in the request: `secrets_for = ['https://files.example.com']`.
- If the reply isn't JSON, or a secret in it isn't a text of at least 6 characters, the body can't be checked. It's thrown away then, and `reply.problem` says so.
- Reading a `Secret` without `expects` is an error, so it's hard to forget.

**What Madi can't know is a secret is saved.** That includes a token in a reply without `expects`, a password you type without naming it, and anything private in a reply. Look at a recording before you share it.

## A database

What a program knows is in its variables, and gone when it ends. With `--database` it also has a file that stays:

```sh
madi run --database shop.db shop.madi
```

The program has the word `database` then, with `run`, `all`, `first`, `add` and `change` as in [the library](library.md#database). This is `stock.madi`:

```madi stock.madi
database.run('create table if not exists stock (tea text primary key, count integer)')
database.run("insert or ignore into stock values ('chai', 3), ('mint', 5)")

Sell := action { tea : String; count : Integer.from(1, 9) }
on(Sell) { s | database.run('update stock set count = count - ? where tea = ?', s.count, s.tea) }
on('look') { print(database.all(Map, 'select * from stock order by tea')) }
never('sold more than there is') { database.first(Integer, 'select min(count) from stock') < 0 }
```

```console
$ madi try --seed 1 --count 200 stock.madi
Broken rule: sold more than there is
    do Sell {"tea":"chai","count":4}
  madi replay stock.gibo

```

- **A step is one change.** What it did is in the file once the step is over. If it's refused or ends with an error, the database is as it was before, like the variables.
- **A recording has everything that was in the database at the start**, as SQL. A replay, a [past](#a-past-as-a-value) and `madi try` work on a copy in memory, so they never touch the file, and other code can ask it anything. If it has more than some megabytes or data about people, think about where you keep the recording. `madi run` doesn't save it.
- `madi record` keeps others from using the file in the meantime, since the recording wouldn't know what they did.
- `madi try` starts with an empty database, and with `--database shop.db` with a copy of that one.
- The start of a program runs each time, also when its [code changes](#changing-the-code-while-it-runs). So write `create table if not exists`.
- Rules and what's drawn can only read.
- SQL gets the time of the step from `current_timestamp` and `date('now')`. `random()` and a few others would be different in a replay, so they're an error that says what to use.
- Rows without an `order by` can come in another order with another version of Madi, which comes with its own SQLite.
- `--last` and `--database` don't go together yet.

## Other services

A program can also use a [database or queue](services.md) that runs somewhere else, such as Postgres, Redis, MongoDB, RabbitMQ, MQTT or Kafka. `--service` gives it a name, and says where it is:

```sh
madi record --service cache=redis://localhost shop.madi
```

`--database postgres://localhost/shop` is the same for one that the program gets as `database`.

The program gets it with `service('cache')`, and never sees the address. That often has a password, so it can also be the name of something in the environment, or in a file for `--secrets`: `--service cache=SHOP_REDIS`.

Nobody can take a copy of a whole server. So the recording has every question with its answer, and a replay gives those answers:

```
click 1798505322.50762 look
called cache [["GET","tea"]]
    ["green"]
> green
```

- **A replay never connects to anything.** Neither does a [past](#a-past-as-a-value) or `madi compare`.
- **Other code can only ask what the recording knows.** If it asks something else, the replay stops there and says what it was. When code changes while a program runs, it starts again, but what it asks the same way isn't asked again.
- **The answers are in the recording**, so think about where you keep one with data about people.
- **If a step is refused, a database forgets what it did**, like the variables. Others such as Redis keep it, since nothing can take that back.
- **One step asks after another.** While a service takes long to answer, everybody waits.
- Rules and what's drawn can only read. So they can `get` from Redis, find in MongoDB and `count` a queue of RabbitMQ. Keep everything else in a variable.
- The types are there too, such as `Mongo.Id` for a field or `Redis.Refused` for an error. Only `open` isn't.
- `madi try` can't make up what a service answers, so it doesn't try such programs. `--last` and `--service` don't go together yet.

### Messages of a queue

`listen` says that messages of a [queue](services.md) are [actions](#actions):

```
Order := action { tea : String; count : Integer }
sold := 0
on(Order) { order | sold += order.count }
never('sold more than there is') { sold > 100 }
service('tasks').listen('orders', Order)
```

Now `{"tea":"chai","count":2}` in the queue `orders` is the same step as if someone had typed `Order {"tea":"chai","count":2}`. So a replay, a [past](#a-past-as-a-value), rules and tests work with it as with any other, and nobody needs the queue for that. A program that listens goes on until Ctrl-C.

- **The queue forgets a message once its step is over.** If the program stops before that, also because of an error, the message comes again the next time. Redis is different: what comes while nobody listens is lost.
- **A message that breaks a rule, or that isn't what the type says, is refused.** With RabbitMQ it goes to where `'x-dead-letter-exchange'` says, and otherwise it's skipped. Madi prints a line about it either way.
- **With a field `message`, the type gets all of it**, for the topic and the key of a message, or if it isn't JSON: `Heat := action { message : MQTT.Message }`. Then `heat.message.topic` says where it came from, and `heat.message.read(Number)` what's in it. The others are `Redis.Message`, `Rabbit.Message` and `Kafka.Message`.
- It has the same names as [without steps](services.md): `listen` for all four, `listen_as` for MQTT and Kafka, and `listen_from_start` for Kafka. The type comes last.
- **If the connection breaks, it tries again** until it works. Only at the start of the program is that an error.
- Messages are done one after another.

## Telemetry

`--telemetry` sends what a program does, and how long it takes, to where people look at that, such as Grafana, as [`Telemetry`](library.md#telemetry) does:

```sh
madi record --telemetry http://localhost:4318 shop.madi
```

The program doesn't need to know. Each step is a span, such as `click order` or `GET /orders/{id}`, with the requests that it made and what came of their replies. What it prints are lines, and errors, refused steps and broken rules are there too. Names and values of an action stay here, but what the program prints doesn't.

The name of the service is that of the program. The headers for a key come from `OTEL_EXPORTER_OTLP_HEADERS`, as in `api-key=abc`. None of this is in the recording, and a replay sends nothing.

## What makes a replay the same

- **Time stands still during a step.** `now` comes from the recording.
- **Every click has its own random numbers.** Asking for more of them in one click doesn't change what the next click gets.
- **Timers aren't saved.** What `every` does follows from the times of the clicks. It catches up just before each click, and at the end.
- **Replies come from the recording**, at the time they arrived. Their random numbers don't change what clicks get.
- **A database begins as it was** when the recording did, and all steps change a copy of it.
- **Object numbers are counted.** `_id` starts from 1 instead of using addresses in memory.

With the code from the recording, a replay also checks that every step prints the same as before.

### On another machine

A recording also says which Madi and what kind of machine made it, such as `iOS ARM` or `Browser WebAssembly`. A replay can't be on the same one everywhere, so it says what's different, and stops at the first step that prints something else:

```
Replay stopped at click 41 of 60: 'turn'
Recorded on macOS ARM with Madi 2026-12-31 4f2a1c2, replayed on Linux x86-64 with Madi 2027-01-15 91bc0d3
The same code did something else this time. That can be the reason. If not, either the recording was edited, or this is a bug in Madi
Recorded: > 0.2566575926597075
Replayed: > 0.25665759265970745
```

- `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `exp`, `log` and `**` with decimals can have another last digit on another kind of machine. Everything else about numbers is the same, and Madi's tests compare that.
- Only what a step prints is in the recording. A variable that's different is only seen once it's printed.
- A version that ends with `changed` was built from code that wasn't committed.
- There's nothing about whose machine it is, such as its name.
- An app that goes on with a recording from another machine leaves these lines as they are, so they say where it began.

## The recording

A recording is plain text. It holds the code and everything you did:

```
gibo 21
program shop.madi
seed 1365559774
madi 2026-12-31 4f2a1c2
machine macOS ARM
code
    latte := 5
    total := 0
    ...
start 1798505322.50705
click 1798505322.50762 latte
> $5
click 1798505322.507977 luck
> $2
end 1798505322.508681
```

| Line | Meaning |
| --- | --- |
| `gibo 21` | The version of the format. Older ones still open and do the same, and their code is written the new way. In a `gibo 1`, a `{` in double quotes had no meaning, so it gets a `\`. Up to a `gibo 2`, `->` was a dot for everything before it, also for a `:=`, `@x` was `[x]`, and `(0)` after the block of a call was for what the call gives. Up to a `gibo 3`, names with a `?` could have [any value](types.md#names-with-) and their functions could change anything, so those get the line `loose names`. Up to a `gibo 4`, `&&`, `\|\|` and what's `??` now always ran both sides and had the same strength, so they become `&&*`, `\|\|*` and `??*`, which still do. Up to a `gibo 5`, lists and maps [forgot the type](types.md#lists-and-maps) of their field or variable, and every call of a function made a new type, so those get the line `loose types`. Up to a `gibo 6`, `.>`, `@>` and `~>` were for everything before them, which gets parentheses, and `$x` was `x.toString`. Up to a `gibo 7`, `&&` and `\|\|` [took any value](language.md#operators), so those get the line `loose logic`. Up to a `gibo 8`, `a ~= b` was `a.same_object?(b)`. Up to a `gibo 9`, everything had `toBoolean`, which is `_to_boolean` in them now. Up to a `gibo 10`, every object had `as`, which gave another object with the same slots and is `_as` in them now. Up to a `gibo 14`, `,` and `;` meant the same and `:=` could come after a type. Those are written [the new way](format.md#what-it-doesnt-do) too, and get the line `loose marks` for the rest. Up to a `gibo 15`, `break` was an error that `loop` caught, so those are `_break` and `_loop` in them now. Up to a `gibo 16`, a [text](library.md#string) could change in place, so those get the line `loose text`, `:=` in a block could [hide a variable around it](language.md#names), which `:=*` and `:*` still do, and `List(Integer)` was written as `list_of(Integer)`. There was also `map_of(Integer)` for a `Map` with any keys, which is `_map_of` in them now. Up to a `gibo 17`, some methods of texts, lists and sets did something else, so those get the word `methods` in that line, and a line could work something out that [nothing uses](language.md#lines-that-do-nothing), so a file that has one gets `#*idle*#` at its start. Up to a `gibo 18`, a name with a capital letter could be one that [Madi has already](language.md#names), which gets the same, and the characters of a text were no texts, so those are `0_ca` and `_Character` in them now, and they get the word `characters` in that line. Up to a `gibo 20`, the library had [other names](format.md#what-it-doesnt-do) such as `writeLine`. A program that also made a `print` of its own has it as `print_` now |
| `program`, `seed` | The name of the program, and where its random numbers start |
| `madi`, `machine` | Which version of Madi made it, as the day and number of its last commit, and on what kind of machine. See [On another machine](#on-another-machine). Older ones don't have these lines |
| `loose names` | Names with a `?` can have any value and their functions can change anything, like in a `gibo 3`. It also means all of the following |
| `loose types` | Lists and maps take anything after they were put somewhere, and types from two calls are never equal, like in a `gibo 5`. It also means the next three |
| `loose logic` | `&&` and `\|\|` take any value, and `0`, `Nil` and what's empty count as false, like in a `gibo 7`. It also means the next two |
| `loose drawing` | The `page` of the playground and the `screen` of an app can change the variables of the program, like in a `gibo 13`. It also means `loose marks` |
| `loose marks` | A variable with a type is `Nil` until it gets a value, and lists and records are printed as `(1; 2)` and `Tea { name = 'chai', price = 5 }`, like in a `gibo 14`. It also means `loose text` |
| `loose text` | `++=` and methods such as `trim!` change the text itself, also under its other names, like in a `gibo 16` |
| `loose characters` | `text.at(0)` gives a character that isn't equal to any text, like in a `gibo 18`. This can have another word before it too, and be before `methods`, as in `loose text characters methods`. Other code gets texts |
| `loose methods` | `at` with two numbers gives a part, as `slice` does now, `find` of a text gives a place, as `position` does now, `remove!` of a list or a `Set` gives the list or whether something was there, `set!(start, end, list)` has the end and not the length, setting an item past the end of a list fills the gap with `Nil`, texts have `%` and `format`, records can't be keys, `JSON.write` sorts names by the alphabet, and `+=` can add a case for the same arguments as one that's there, like in a `gibo 17`. The line can have other words next to it, as in `loose drawing methods`. [Other code](#changing-the-code-while-it-runs) for that recording gets the methods of now |
| `loose functions` | A name calls its function, also with the type `Function`, and an argument without a type gives the function that it got, like in a `gibo 19`. Code that you write for that recording now does what it does now, as for `methods` |
| `last minutes` | It was made with [`--last`](#only-the-last-minutes) |
| `marks end` | What the names of secrets end in, so that nobody can type one. `madi compare` leaves it out |
| `web site` | A site that the program may reach |
| `secret name site` | The name of a secret, without its value |
| `database` | What was in the [database](#a-database) at the start, as SQL that makes it again, indented by four spaces |
| `service name kind` | One of the [other services](#other-services) that it used, without its address. |
| `code` | The program follows, indented by four spaces. Each file of a module comes after a line such as `#: file cart/prices.madi` |
| `state` | In place of `code`, if the start is gone: what the program was like when the recording starts, with its code, indented by four spaces |
| `start time` | The start of the program, or of what's left |
| `click time name` | A click |
| `do time Type {...}` | An [action](#actions), with its fields in JSON |
| `enter time name=value` | Something typed or picked. Used by apps |
| `run time code` | A line of code that ran inside the program. Used by the playground |
| `code time` | Other code from there on, indented by four spaces |
| `ask number method address` | A web request that the step above made. Its headers, an empty line and its body follow, indented by four spaces |
| `called name question` | What the step above asked [another service](#other-services), as JSON. The answer follows, indented by four spaces. Below `refused` it's what the rules asked once the step was undone |
| `failed name question` | The same for an error, with its message and code |
| `refused name` | The step above broke this rule, so it was undone |
| `visit time number METHOD address` | A request to a [website](websites.md). Its headers, an empty line and its body follow, indented by four spaces. `visitor` in the headers is who it was |
| `sent number status` | What the request with that number got, with its headers and body in the same way. A picture only has its size and hash |
| `wait time` | A visitor waited until then, so timers ran |
| `refused Error: why` | There was an error in the step above, so it was undone |
| `reply time number status` | The reply to the request with that number, with its headers and body in the same way |
| `reply time number failed why` | There was no reply |
| `end time` | The end |
| `> text` | A line that the step above printed |
| `\| text` | The same for a line that wasn't finished |
| `! text` | The error that stopped the step above |

It has everything you typed, so look at it before you share it.

## When a replay stops

| Reason | What to do |
| --- | --- |
| The changed code has no `on` for a click. The message lists the ones it has | Bring it back, or record again |
| The changed code makes a web request that has no saved reply. The message shows it | [Say what it gets](#replies-that-are-not-in-the-recording), or record again |
| The changed code throws an error. The message has the line | Fix it and replay again |
| The same code did something else | The recording was edited, it's from [another machine](#on-another-machine) or version, or it's a bug in Madi. The first line that differs is shown. It can also be an older recording with letters such as é or 마. Until the end of December 2026 each of their bytes counted as a character, so a program that asks for sizes or positions in such text does something else now. Give it the code as a file to replay it anyway |

`madi replay` ends with exit status 1 then, so it can be used as a test.

## Changing the code while it runs

A program can go on with other code. The new code starts as if it had always been there, without printing anything, and then what the steps did is put back:

| In the program | What happens |
| --- | --- |
| A variable that's still how it started | It gets the new start |
| A variable that a step changed | It keeps its value |
| A function, an `on` or an `every` | The new one takes over. A timer goes on counting where it was |
| A record | It gets the type that has the same name now, with the defaults of new fields |
| A function with variables of its own that changed, like a counter | The old one stays, with its old code |
| A name that's not in the new code | It's gone |
| A request that the start made before | It isn't sent again. If the reply is still to come, the new block gets it |

The files of its modules can change too, and the same goes for their variables.

So if `price := 5` becomes `price := 9` and `total := 0` becomes `total := 100` after a sale, the price is 9 and the total stays.

- "How it started" compares values. A variable that went from 5 to 9 and back to 5 counts as one that nobody touched.
- A list that a step added to stays as a whole, also if its start has other items now.
- If the new code can't start, the old code goes on.

`madi replay shop.gibo` makes the same changes at the same steps. With another file, `madi replay shop.gibo shop.madi`, that one is used from beginning to end, and changes in the recording don't count.

## A past as a value

`Replay.open(path)` returns a recorded session as a value, and `Replay.past(text)` does the same for the text of one. In a recorded program, `past` is everything up to the current step. Its variables can be read like on any other object:

```madi
code := "price := 5\ntotal := 0\non('buy') \{ total += price }\n"
steps := "start 100\nclick 101 buy\nclick 102 buy\nclick 103 buy\nend 110\n"
run := Replay.past(Replay.header('shop.madi', code, 1) ++ steps)
run.total                                       # => 15
run.at(1).total                                 # => 5
```

You can change the code, what happened, or both. Each change returns a new past, and the old one stays as it is:

```madi
run.with { price = 9 } .total                   # => 27
run.without(2).total                            # => 10
run.with { price = 9 } .without(2).total        # => 18
run.from(2).with { price = 9 } .total           # => 23
run.add('buy').total                            # => 20
run.from(2).add { total = 100 } .total          # => 110
```

| Changes the code | |
| --- | --- |
| `with { name = value }` | Another start for variables |
| `with { on('name') { ... } }` | Another `on` |
| `with_code(text)` | Other code |

| Changes what happened | |
| --- | --- |
| `without(name)`, `without(number)` | Leaves out every click with that name, or one step |
| `without(run.Add)` | Leaves out every action of a type |
| `add(name)` | One more click |
| `add(run.Add { ... })` | One more action |
| `add { ... }` | One more step, which runs the block in the program |
| `add(step)` | A step from the `steps` of another past, at its own time |

These start at the beginning, or for `add` at the end. `from(number)` comes before `with`, `with_code` and `add` to say at which step instead. What the steps before it did stays, as in [Changing the code while it runs](#changing-the-code-while-it-runs). One more than the number of steps means from now on.

A step that's added moves the numbers of the ones after it, but not their random numbers.

| Looks at it | |
| --- | --- |
| `at(number)`, `as_of(time)` | The same past after that step, or at that time |
| `get(name)`, `names` | A variable, for names that a past uses itself, and the names of all of them |
| `steps`, `size` | The steps, and how many there are. Each has `kind`, `name`, `time`, `action?` and `answer?` |
| `printed` | What it printed |
| `follow(name)` | What a variable was after every step, as a list. Each has `step`, `value` as text, `changed?`, `timers?` if timers before the step changed it, and `amount`, which is the number, or how many items a list or map has |
| `inside(number)` | What each variable was while that step ran, see below. 0 is the start |
| `compare(other)` | What each step did differently |
| `kept` | Variables with another start that kept their value, since steps had changed them |
| `missed` | The numbers of clicks that the changed code has no `on` for |
| `broken` | Every time that a [rule](#rules-that-always-hold) broke, and at the end what should have happened. Each has `rule`, `step`, `time` and `where` |
| `pending` | What `eventually` still waits for |
| `problem` | Why it can't be known how it ended, or `Nil` |

`broken.first` is the step to look at when a rule doesn't hold, also with other code:

```madi
rule := "always('less than 20') \{ total < 20 }\n"
bad := run.with_code(code ++ rule).with { price = 9 }
bad.broken.first.step                           # => 3
bad.broken.first.to_string                      # => "less than 20, at click 3 of 3: 'buy'"
run.with_code(code ++ rule).broken              # => []
```

`inside` runs a step again and keeps [what each variable was](#what-each-variable-was). Printing it shows the code with the values, and `line(number)` gives every time that something on a line ran:

```madi
total := run.inside(3).line(3).last
total.at('price')                               # => '5'
total.at('total')                               # => '15'
total.values.at('total')                        # => '10'
```

These are texts, as the program goes on to change the real values. `values` is before the line, `changed` has what's different after it, and `at` gives the newer of the two. `gave` is what came out, `call?` is `True` for a call of a function or block, and `inside` is the place of what's around it in `run.inside(3).ran`, which has everything in order.

Nothing is sent. If changed code asks for a page that has no saved reply, everything after that can't be read until `suppose { request | Web.Reply { ... } }` says what it gets. `suppose(['https://example.com/* 200 text'])` takes the same texts as [`--reply`](#replies-that-are-not-in-the-recording), and `suppose_similar` is `--similar`. `last_value('shop.fx.rates')` gives what `madi show --last` prints.

A past runs its steps again to find out, and remembers the answer. A program whose `on` looks at its own past does that again in each of them, so with many such clicks it takes long: 30 of them took about 10 seconds in a test.

## Many recordings

One recording says that a change did something. Many of them say how often, and when. Keep some from people who really use the program, and look at what a change does to all of them before it goes out. Here is a program:

```madi teas.madi
total := 0
on('tea') { text |
    cost := text.to_integer * 3
    total += cost
    print(text, ' teas for $', cost)
}
on('total') { print('All of it is $', total) }
```

And with a change, a discount for larger orders:

```madi teas_new.madi
total := 0
on('tea') { text |
    cost := text.to_integer * 3
    if(cost >= 15) { cost -= 1 }
    if(cost >= 60) {
        cost -= 6
    }
    total += cost
    print(text, ' teas for $', cost)
}
on('total') { print('All of it is $', total) }
```

`madi compare` takes any number of recordings, or folders with them, and the changed program last. This makes 20 recordings first:

```console
$ for a in 1 3 5 7 9; do for b in 2 4 6 8; do printf "tea=$a\ntea=$b\ntotal\n" | madi record teas.madi; done; done > said
$ madi compare teas*.gibo teas_new.madi
20 recordings with 60 steps
      4 give the same
     16 give something else, in 1 way

1. tea, in 16 recordings (22 of 40 times)
   Only when the first number in '5 teas for $15' is 5 or more, and not 4 or less
   For example teas-10.gibo, step 1: tea=5
       5 teas for $15  →  5 teas for $14
   Because of that, later steps differ too: total (16)
   For example step 3: total
       All of it is $27  →  All of it is $26

No recording runs these changes, so nobody knows what they do:
    line 6: cost -= 6
```

- **Every step runs with the old and the new code, side by side.** What's compared is what it prints, sends and asks for, its errors, the rules it breaks, and all variables. So a change that nobody sees yet, as in a number that's printed next week, is there too.
- **The same difference in many recordings is one.** Numbers and what was given to a step don't count as different.
- **Errors and broken rules come first,** then what happens in the most recordings. Only the first 10 are shown, so add [rules](#rules-that-always-hold) for what must never happen. They can't get lost among what you changed on purpose.
- **"Only when" is a guess from the steps,** and there's none if chance could explain it. It looks at what was given to the step, variables, fields of the record that the step is about, and numbers that the old code printed. "Nearly only when" has a few exceptions.
- **"Because of that"** has the steps that do the same as before if nothing before them was different, and an example of what someone sees then. If a list or table from the start is different, there's one for every kind of step, since those say what it's used for.
- **It can't know what you wanted.** A difference can be a mistake or the reason for the change. Look for the ones you didn't expect.
- **It ends with exit status 1** if anything differs.

What the recordings don't have, they can't tell:

- **Changed lines that never ran** are listed at the end. A line counts as run if any part of it did, so write a block on lines of its own to know about it.
- **A line can run without the case that matters.** With `>` instead of `>=`, only a tea for exactly that price is different. If the code changed and no recording shows it, Madi says so. `madi try` finds more cases.
- **People would have done something else** with another price or another page. The steps stay the same.
- **A new web request has no saved reply.** The recording is under "Not known" then, and only the steps before it count.
- **A recording that does something else with its own code** isn't used, for example if it was edited.

A few hundred recordings with a hundred steps each take about half a minute, on all processors of the computer. Recordings have everything that people typed, except [secrets](#web-requests), so be careful with those of others.

## One module

A [module](language.md#files-and-libraries) can be recorded by itself, in any program. The program doesn't need `on`, and can use files or the web as always. What goes in and out of the module is saved, and you can try another version of it on that. Here is a shop:

```madi shop.madi
needs(random)

price := { name | name == 'tea' ? 4 ! 6 }
pay := { names |
    if(names.size == 0) { throw('The cart is empty') }
    print('Paid ', names.sum { n | price(n) })
    'order-' ++ random(1).to_string
}
```

```madi day.madi
shop := use('shop')
print(shop.price('tea'))
print(shop.pay(['tea', 'cake']))
```

This one is for next week:

```madi shop_new.madi
needs(random)

price := { name | name == 'tea' ? 4.5 ! 6 }
pay := { names |
    if(names.size == 0) { throw('The cart is empty') }
    print('Paid ', names.sum { n | price(n) })
    'order-' ++ random(1).to_string
}
```

`madi record --module` runs the program and saves `shop.gibo`. `madi compare` then does the same calls with the new version, and prints where it differs:

```console
$ madi record --module shop day.madi
4
Paid 10
order-0
$ madi compare shop.gibo shop_new
price('tea')  4  →  4.5
pay(['tea', 'cake'])  print('Paid ', 10)  →  print('Paid ', 10.5)
```

- **Without a second name, it compares with the module as it is now.** So you can record, change `shop.madi`, and look at what that did.
- **The rest of the program doesn't run.** Neither does anything outside of the module. What it asked for, such as `Web.fetch`, `now` or a file, gets the answer from the recording. So nothing is sent, written or bought again.
- **It ends with exit status 1** if something differs, so a recording is a test that nobody had to write.
- Arguments of the program go after it, as in `madi record --module shop day.madi monday`. It can also be a folder.
- Results go to the standard output, and how many calls differ to the standard error.

### What counts as different

| | Printed as |
| --- | --- |
| Another answer | `price('tea')  4  →  4.5` |
| An error, or none anymore | `price('milk')  6  →  Error: No milk` |
| It does something else outside, or calls a block with something else | `print('Paid ', 10)  →  print('Paid ', 10.5)` |
| It doesn't do that anymore, or does more | `no longer print('Paid ', 10)`, `now print('Hi')` |
| It leaves an argument in another state | `leaves [1, 2]  →  leaves [2, 1]` |
| It asks for something that the old one never did | `asks for Web.fetch('https://example.com/new'), which is not in the recording` |

Asking less often, earlier or later is fine, as with a new cache. So are names that start with `_`, since nobody outside sees them.

### What's in the module

- **Folders in its folder are a part of it.** Other modules that it uses are outside, so their answers come from the recording too.
- **Libraries that only work something out,** such as `HTML` and `CSS`, are the real ones.
- **Functions, and what returns `SCOPE`, stay on their side.** The other one gets a stand-in, so their calls are recorded as well. In the results they have a number, as in `an object#1.total`.
- **What a type makes goes over with its fields,** as lists and texts do. Calling its methods from outside isn't recorded, so a method that changed only shows when a function of the module uses it.

### What it can't do

After recording, Madi compares the module with itself, and says so if even that differs. These are the reasons:

- **Every call gets what it got then.** If a new price would have made someone buy less, the recording doesn't know that.
- **Calls that ran [at the same time](language.md#doing-more-than-one-thing-at-once) are done one after another.** `within` uses the real time.
- **A list or map that both sides keep and change** is only seen when it's in a call.
- **While recording,** the module's own objects can't be made into other types outside of it with `with`, `+=` doesn't work on their fields or on variables of the module, and functions of the module can't have [words between blocks](language.md#words-between-blocks).
- Only the first one is recorded if a program uses the module with [other things handed in](language.md#what-a-file-may-use).

**The recording has everything that went in and out,** also what's in a file or a reply, and passwords from `Environment`. Only a `Secret` is left out. Look at it before you share it.

### The recording of a module

It's text too, and starts with `gibo module 1`. Every line starts with what it is:

| Line | Meaning |
| --- | --- |
| `madi version`, `machine kind` | [Where it was recorded](#on-another-machine) |
| `module path`, `here folder` | Which module, and its `HERE` |
| `word name value` | Plain data that it asked for with `needs`, such as `args` |
| `thing number function sizes`, `thing number object type names` | Something with a stand-in: how many arguments it takes, or what it has |
| `call number in thing name [arguments]` | A call into the module, or into an object from it. `in` is the number of the ask that it happened during, or 0 |
| `ask number in thing name [arguments]` | What the module called outside of it, during the call `in` |
| `left number [arguments]` | What the arguments were after the call, if it changed them |
| `answer number value`, `error number error` | How it ended |

`ModuleRecording.during(path) { ... }` gives such a text for what a block does with a module. `ModuleRecording.compare(ModuleRecording.read(text), path)` gives the `differences`.

## From Madi

The commands are written in Madi, in [`stdlib/replay/`](../stdlib/replay/replay.madi), and a program can use the same parts:

```madi
printed := []
out := { text | printed.push!(text); Nil }
code := "n := 0\non('up') \{ n += 1; print(n) }\nevery(10) \{ print('tick') }"

session := Replay.start(1, 100, code, @out)
session.click!('up', 105)
session.click!('up', 112)
session.end!(115)
printed.join                # => "1\ntick\n2\n"
session.contains?('down')   # => False
```

`Replay.start` takes the seed, the time, the code and a function for what the program prints. It returns an object with:

| Name | What it does |
| --- | --- |
| `click!(name, time)` | A click. Runs the timers before it first |
| `act!(value, time)` | An [action](#actions), as a record or as text |
| `enter!(text, time)` | Something like `'amount=4.50'` |
| `run!(code, time)` | Runs code inside the program |
| `change!(code, time)` | Goes on with other code |
| `problem_with(code)` | Why that code can't start, or `Nil` |
| `kept` | Variables with another start that kept their value |
| `reply!(number, reply, time)` | The reply to a web request |
| `visit!(number, visit, time)` | A request to a [website](websites.md), as a `Replay.Visit { method = 'GET'; address = '/teas' }`. `respond.set!(0, { number, reply \| ... })` says what to do with replies |
| `unanswered` | The numbers of requests without a reply |
| `broken`, `just_broken`, `pending` | The [rules](#rules-that-always-hold) that broke so far, those that the last step broke, and what `eventually` waits for. The session itself always goes on |
| `end!(time)`, `wait!(time)` | Runs the timers up to then |
| `step!(step)` | Does a step from a recording |
| `contains?(name)`, `knows?(name)` | Whether there's an `on` for it. `knows?` also accepts `name=text` |
| `names` | Every name with an `on` |

For recordings there's `Replay.parse(text)`, which returns one with `program`, `seed`, `code` and `steps`, and `Replay.again(recording, name, code, out) { step | ... }`, which replays it and returns what stopped it, or `Nil`. The block runs before each step.

### Web requests from Madi

A sixth argument to `Replay.start` lets the program use `fetch`. It's an object with `access` and `send`. `send` gets each `Request` and returns a number for it, and the reply goes to the session's `reply` later, with that number:

```madi
sent := []
web := type {
    access := Web.access(['https://example.com'], [])
    send := { request | sent.push!(request.url); sent.size }
} { }
code := "fetch('https://example.com/tea') \{ r | print(r.body) }"
shop := Replay.start(1, 100, code, @out, { host | host.none }, web)
printed.clear!
shop.reply!(1, Web.Reply { status = 200; body = '4.50' }, 101)
printed.join                # => "4.50\n"
sent                        # => ['https://example.com/tea']
```

`Web.access` takes the sites, and secrets with a site and a value. In a test the value can be anything, as with `Web.access(['https://example.com'], [Web.secret('SHOP_KEY', 'https://example.com', 'only a test')])`, and a program can be tested without one, as above.

### Going on from a saved state

A session that begins with `Replay.start_with_state` can give what it's like as text, with `save_state`. `Replay.resume` makes one that goes on from there, also in another run of Madi, without doing the steps before it again:

```madi
counter := "total := 0
on('add') \{ total += 5; print(total) }"
first := Replay.start_with_state(1, 100, counter, @out)
first.click!('add', 101)
state := first.save_state
printed.clear!

second := Replay.resume(state, @out)
second.click!('add', 102)
printed.join                # => "10\n"
```

Everything the program made is in there: variables, records, functions with their own variables, timers, rules, and what comes next from `random`. The code is too, so this goes on with other code: `second.change(new_code, time)`. Both take a language and `web` at the end, the same ones as before, since the state doesn't have them.

Nothing is printed until the next step. The text only works with the same version of Madi and the same language, and `resume` throws an error otherwise. There's no `past` before the state, because it doesn't say what happened.

`save_state` throws an error for what it can't save:

- something that waits, such as `sleep` or a `fetch` without a block that has no reply yet
- a type that a step made, or one that a changed program has under the same name while something still uses the old one
- a program that gets secrets

Asking again after a later step can work.

### Adding words

A fifth argument to `Replay.start`, and a last one to `Replay.again`, gives the program more words. It's a function that gets a scope called the host, and returns a scope with the words:

```madi
shown := []
language := { host |
    score := 0
    host.after { shown.push!(score) }
    words := { | win := { points | score += points }; SCOPE }
    words()
}
quiet := { text | Nil }
game := Replay.start(1, 0, "on('goal') \{ win(3) }", @quiet, @language)
game.click!('goal', 1)
shown                       # => [0, 3]
```

The host has:

| Name | What it does |
| --- | --- |
| `on`, `every`, `now` | The same as for the program |
| `after { ... }` | Runs after the start and after every step, for example to draw |
| `print(text)` | Prints |
| `forget`, `stop` | Removes every `on`, or every timer |
| `entered(name)` | What was entered under a name, or `Nil` |
| `enter(name, value)` | Changes that, for example to clear a box after a click |
| `get(name)` | A variable of the program |
| `define(name, value)` | Gives the program another word later, or changes it. A variable of the program with that name wins |
| `drawing(block)` | The same block, but it can only change what it made itself, as with [`read_only`](types.md#read_only). For one that says what's on the screen, since it runs again and again |
| `later(block)` | For a block that was written in such a one but runs later, such as what a button does. It can change everything |
| `make_notes()` | Has `get(name)`, `set(name, value)`, `count()` and `clear()`, for what the words have to know from one to the next while something is drawn |
| `restart { ... }` | Runs before [changed code](#changing-the-code-while-it-runs) takes over, to forget what the old code said when it started |
| `restarting?` | Whether that's going on right now |
| `saving { ... }` | Runs before the [state is saved](#going-on-from-a-saved-state), to forget what can be made again |
| `none` | An empty set of words |

A new word shouldn't reach outside by itself, such as reading a file, since a replay wouldn't get the same answer.
