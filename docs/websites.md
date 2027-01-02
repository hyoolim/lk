# Websites

A program can be a website. What it does for each address goes in an `on`, as for a click, and Madi has the server. Everything that visitors do is a step, so [rules](record-and-replay.md#rules-that-always-hold), `madi replay` and `madi try` work for websites too.

- [A first one](#a-first-one)
- [Addresses](#addresses)
- [Replies](#replies)
- [Forms and types](#forms-and-types)
- [Uploads](#uploads)
- [Visitors](#visitors)
- [Logins](#logins)
- [Logins with Google and others](#logins-with-google-and-others)
- [Keeping data](#keeping-data)
- [Files](#files)
- [When something goes wrong](#when-something-goes-wrong)
- [Let Madi look for mistakes](#let-madi-look-for-mistakes)
- [Recordings](#recordings)
- [For others to see](#for-others-to-see)
- [What's missing](#whats-missing)

## A first one

This is `teas.madi`:

```madi teas.madi
Order := type { count : Integer.from(1, 9) = 1; gift : Boolean }
stock := Map.new([['green', 5], ['chai', 3]])

on(Get('/')) {
    page {
        lang = 'en'
        head { title('Teas') }
        body {
            h1('Teas')
            ul { stock.each { tea, left | li { a { href = '/teas/' ++ tea; text(tea) } } } }
        }
    }
}

on(Get('/teas/{name}')) { r |
    left := stock.at(r.at('name'))
    if(!left.nil?) {
        page {
            lang = 'en'
            head { title(r.at('name')) }
            body {
                p("{left} left")
                form {
                    method = 'post'
                    input { type = 'number'; name = 'count'; aria_label = 'How many'; value = '1' }
                    label { input { type = 'checkbox'; name = 'gift' }; text('It is a gift') }
                    button('Order')
                }
            }
        }
    }
}

on(Post('/teas/{name}'), Order) { order, r |
    stock.set!(r.at('name'), stock.at(r.at('name')) - order.count)
    redirect('/teas/' ++ r.at('name'))
}

never('sold more than there is') { stock.values.any? { left | left < 0 } }
```

```console
$ madi check teas.madi
No mistakes found in 1 file
```

Start it with `madi run teas.madi`, or with `madi record teas.madi` to save what happens, and open `http://localhost:8000`. Ctrl-C stops it. What the program knows is in its variables, and it starts from the beginning each time, unless it [keeps data in a file](#keeping-data).

You can change the file while it runs. The next request gets the new code, and [variables keep their values](record-and-replay.md#changing-the-code-while-it-runs).

A bigger website can have [more than one file](record-and-replay.md#more-than-one-file). A module asks for the words that it uses, as in `needs(on, Get, page)`.

[`examples/expenses.madi`](../examples/expenses.madi) is a bigger one, with styles.

## Addresses

`Get`, `Post`, `Put`, `Patch` and `Delete` take a path. A name in braces stands for one part of it, whatever that is:

| For `/teas/green` there's | |
| --- | --- |
| `on(Get('/teas/green'))` | Comes first, since it says the most |
| `on(Get('/teas/{name}'))` | Is for all others |

An address that no `on` is for gets a 404, and one with another method a 405. Neither is a step.

The block gets the request, here `r`. It can leave it out.

| Name | What it is |
| --- | --- |
| `r.at(name)` | The text with that name in the path, after the `?`, or in the form, in this order. `Nil` if there's none, or the default with `r.at(name, default)` |
| `r.all(name)` | All with that name, as a list |
| `r.json` | The JSON that was sent, or `Nil` |
| `r.as(Type)` | What was sent as a [type](#forms-and-types) |
| `r.visitor` | Who it is. See [Visitors](#visitors) |
| `r.header(name)` | A header, or `Nil`. Write its name as a text in the program, since only those are kept in the recording |
| `r.method`, `r.address`, `r.path`, `r.body` | The rest, as it was sent |

## Replies

What the block gives is the reply:

| Value | What the visitor gets |
| --- | --- |
| `page { ... }` | A page, made and checked as with [`HTML.page`](html.md) |
| `redirect('/teas')` | Goes to another page. Do this after a `Post`, so that loading the page again doesn't send the form twice. For another site it takes a `URL` |
| `json(value)` | [JSON](library.md#json) |
| A text | The text as it is, and not as HTML |
| `Reply { status = 201; headers = [...]; body = ... }` | Anything else, such as a picture or a CSV file |
| `Nil` | A 404 for a `Get`, and an empty reply for the others |

Anything else is an error.

`HTML` and [`CSS`](css.md) are there too. `style(CSS.text)` in the `head` has all styles that were made with `CSS.style`. A page puts text in as text, so what a visitor writes can't become a part of the page. `add(Markdown.tree(text))` puts in what someone wrote with [Markdown](library.md#markdown), which is safe too.

A block can wait, as with `fetch` or `sleep`. Others are served in the meantime, so look at variables again after it.

## Forms and types

With a type, the program only gets what fits it:

```
Order := type { count : Integer.from(1, 9) = 1; gift : Boolean; note : String? }
on(Post('/teas/{name}'), Order) { order, r | ... }
```

The fields come from the path, from after the `?`, and from the form or JSON. Others are ignored. What doesn't fit gets a 422 that says why, such as `count: '20' is not an Integer from 1 to 9`, and nothing happens.

- A field that's empty in a form is `Nil` for a type with `?`.
- A box that isn't ticked is `False`, and one that is `True`.
- `List(String)` takes all values with that name.
- `Date`, `Money.in('USD')` and [your own types](types.md) work as well.

## Uploads

```
Photo := type { title : String; picture : Upload }
on(Post('/photos'), Photo) { photo | photos.set!(photo.title, photo.picture); redirect('/photos/' ++ URL.encode(photo.title)) }
on(Get('/photos/{title}')) { r |
    found := photos.at(r.at('title'))
    if(!found.nil?) { Reply { headers = [['content-type', found.type]]; body = found.data } }
}
```

An `Upload` has a `name`, a `type` and its `data`. The form needs `enctype = 'multipart/form-data'` and `method = 'post'`. The name and type are what the visitor says, so don't rely on them. Uploads are in the recording, and a request can have up to 10 MB.

## Visitors

`r.visitor` is a text that stays the same for the same browser, and is different for others:

```
carts := Map.new
on(Post('/cart/{tea}')) { r |
    if(!carts.contains?(r.visitor)) { carts.set!(r.visitor, []) }
    carts.at(r.visitor).push!(r.at('tea'))
    redirect('/cart')
}
```

A program that uses it sends a random cookie, which pages can't read. The program and the recording never see that cookie, only a hash of it. So nobody can use a recording to pretend to be someone else.

Forms from other sites are refused with a 403, so that they can't do anything in the name of a visitor.

## Logins

A field with the type [`Password`](library.md#password) can only be asked for its `hash`, and whether it `matches?` one. The program never sees the text, and it's not in the recording. This is `members.madi`:

```madi members.madi
Login := type { name : String.where('not empty') { s | s.trim != '' }; password : Password }
accounts := Map.new
logged_in := Map.new

login_page := { path, message, autocomplete |
    page {
        lang = 'en'
        head { title(message) }
        body {
            h1(message)
            form {
                method = 'post'
                action = path
                label { text('Name '); input { name = 'name'; autocomplete = 'username' } }
                label { text('Password '); input { type = 'password'; name = 'password'; autocomplete = autocomplete } }
                button('Go')
            }
        }
    }
}

on(Get('/')) { r | "Hello {logged_in.at(r.visitor) ?? 'stranger'}" }
on(Get('/sign-up')) { login_page('/sign-up', 'Sign up', 'new-password') }
on(Get('/log-in')) { login_page('/log-in', 'Log in', 'current-password') }

on(Post('/sign-up'), Login) { login, r |
    if(!login.password.at_least?(8)) {
        login_page('/sign-up', 'The password needs at least 8 characters', 'new-password')
    } else if(accounts.contains?(login.name)) {
        login_page('/sign-up', 'That name is taken', 'new-password')
    } else {
        accounts.set!(login.name, login.password.hash)
        logged_in.set!(r.visitor, login.name)
        redirect('/')
    }
}
on(Post('/log-in'), Login) { login, r |
    if(login.password.matches?(accounts.at(login.name))) {
        logged_in.set!(r.visitor, login.name)
        redirect('/')
    } else {
        login_page('/log-in', 'Wrong name or password', 'current-password')
    }
}
on(Post('/log-out')) { r | logged_in.remove!(r.visitor); redirect('/') }

always('whoever is logged in has an account') { logged_in.values.all? { name | accounts.contains?(name) } }
```

```console
$ madi check members.madi
No mistakes found in 1 file
$ madi try --seed 1 --count 100 members.madi 2>&1
Nothing broke, with 100 tries and --seed 1
```

- Look at `logged_in` in every block that isn't for everyone.
- Don't say whether the name or the password was wrong. `matches?` takes as long for a name that isn't there.
- The name of the field needs `password` in it, as in `new_password`. That's how the server knows what to keep secret, before it knows the type.
- To keep accounts, put the hash into a text column of a [database](#keeping-data).
- Nothing stops someone from trying many passwords yet, apart from the time that each takes. The server in front can limit how often one computer may ask.
- Use HTTPS for a real website, see [For others to see](#for-others-to-see). Without it, anyone on the way can read passwords.

A recording has what the program asked about a password, and the answers. The hash is in it too, so keep it as safe as the accounts. Changed code can't ask anything else about an old password, and `madi replay` says so.

## Logins with Google and others

Visitors can use an account that they have somewhere else. This works with every service that has OpenID Connect, such as Google, Microsoft, Okta, Auth0, Amazon Cognito and your own Keycloak. This is `google.madi`:

```madi google.madi
google := LoginService { address = 'https://accounts.google.com'; id = 'my-shop.apps.googleusercontent.com'; secret = secret('GOOGLE_KEY') }
Person := type { sub : String; name : String?; email : String? }
logged_in := Map.new

on(google.at('/log-in/google'), Person) { person, r |
    logged_in.set!(r.visitor, person)
    redirect('/')
}
on(Get('/')) { r |
    person := logged_in.at(r.visitor)
    page {
        lang = 'en'
        head { title('Teas') }
        body { if(person.nil?) { a { href = '/log-in/google'; text('Log in with Google') } } else { p("Hello {person.name ?? 'you'}") } }
    }
}
on(Post('/log-out')) { r | logged_in.remove!(r.visitor); redirect('/') }

always('everyone who is logged in is someone') { logged_in.values.all? { person | person.sub != '' } }
```

```console
$ madi check google.madi
No mistakes found in 1 file
```

```sh
GOOGLE_KEY=... madi run --web accounts.google.com --secret GOOGLE_KEY google.madi
```

A link to `/log-in/google` takes the visitor to Google. Once they're back, the block runs with who they are. Everything in between is up to Madi: the program never sees a code or a token, and they aren't in the recording. That only has a step such as `LOGIN /log-in/google` with the fields of `Person`, so a replay needs no service, and `madi try` makes up people.

To set it up, register your website at the service. It asks where to send people back to, which is the path of the `on` with `/done` behind it, such as `https://teas.example.com/log-in/google/done`, or `http://localhost:8000/log-in/google/done` to try it. Then it gives you an `id` and a secret.

- **Know people by `sub`**, which stays the same for an account, also if its name or email changes. It's only unique within one service.
- **An `email` can belong to someone else at some services**, so don't use it to find an account that was made in another way. Madi leaves it out if the service says that nobody checked it.
- The type says what the program gets, and only that is in the recording. Without one, `r.json` has all that the service said.
- The server in front has to pass on `Host` and `X-Forwarded-Proto`, which [Caddy](#for-others-to-see) does. They say what the address of the website is.

| `LoginService` has | |
| --- | --- |
| `address` | What the service calls itself. For Microsoft it's `https://login.microsoftonline.com/` with your tenant and `/v2.0`, and for Keycloak `https://your.server/realms/` with the name of the realm |
| `id`, `secret` | What the service gave you. Some need no secret |
| `scope` | What to ask for, `'openid email profile'` unless you say otherwise |
| `more` | Other parts for the address of the service, such as `[['prompt', 'select_account']]` |
| `failed` | Where to go if it didn't work, or if the visitor changed their mind. Otherwise they see a short text. The terminal says why |
| `authorize`, `token`, `person` | For services without OpenID Connect, see below |

GitHub has an older way to log in. It doesn't say where its parts are, so the program has to, and it needs `--web` for both sites:

```
Account := type { id : Integer; login : String }
github := LoginService {
    address = 'https://github.com'; id = 'Iv1.abc'; secret = secret('GITHUB_KEY'); scope = 'read:user'
    authorize = 'https://github.com/login/oauth/authorize'
    token = 'https://github.com/login/oauth/access_token'
    person = 'https://api.github.com/user'
}
```

Apple wants a secret that's [signed with your key](library.md#tokens-for-google-and-apple), and a new one at least every six months:

```
apple := LoginService {
    address = 'https://appleid.apple.com'; id = 'com.example.teas'; scope = 'openid email'; more = [['response_mode', 'form_post']]
    secret = secret('APPLE_KEY').jwt(
        Map.new([['iss', 'TEAM123456'], ['iat', now], ['exp', now + 150.d.seconds], ['aud', 'https://appleid.apple.com'], ['sub', 'com.example.teas']])
        Map.new([['kid', 'KEY1234567']])
    )
}
```

## Keeping data

A shop shouldn't forget its orders when the server stops. With `--database shop.db`, a program has the word `database` for a file with tables, see [its methods](library.md#database) and [what a recording has of it](record-and-replay.md#a-database). This is `kept.madi`:

```madi kept.madi
database.run('create table if not exists orders (id integer primary key, tea text not null, count integer not null, day text not null);
create table if not exists stock (tea text primary key, count integer not null)')
database.run("insert or ignore into stock values ('green', 5), ('chai', 3)")

Order := type { tea : String; count : Integer.from(1, 9) = 1 }
Saved := type { id : Integer; tea : String; count : Integer; day : Date }

on(Get('/orders')) { json(database.all(Saved, 'select * from orders order by id desc limit 50')) }
on(Post('/orders'), Order) { order |
    left := database.first(Integer, 'select count from stock where tea = ?', order.tea)
    if(left.nil? || left < order.count) {
        Reply { status = 409; body = 'There is not enough of it' }
    } else {
        database.run("insert into orders (tea, count, day) values (?, ?, date('now'))", order.tea, order.count)
        database.run('update stock set count = count - ? where tea = ?', order.count, order.tea)
        redirect('/orders')
    }
}
never('sold more than there is') { database.first(Integer, 'select min(count) from stock') < 0 }
```

```console
$ madi check kept.madi
No mistakes found in 1 file
$ madi try --seed 1 --count 100 kept.madi 2>&1
Nothing broke, with 100 tries and --seed 1
```

```sh
madi run --database shop.db kept.madi
```

Each request is one change of the file: an error or a broken rule in it leaves nothing behind, and a server that's cut off has all orders that a visitor got a reply for. A block that waits, as with `fetch`, has what it did before that in the file already.

`madi run` keeps nothing else, so data of visitors is only in that file. SQLite is enough for one server, and `sqlite3 shop.db` can look into the file while it runs.

## Files

```sh
madi run --files public teas.madi
```

`public/logo.png` is at `/logo.png` then, and `index.html` in a folder is what the folder shows. An `on` for the same address comes first. Names that start with a dot are never shown. Files aren't steps, and aren't in the recording.

## When something goes wrong

An error in a block, and a step that breaks a rule, never happened: all variables are as they were before, and requests to others that it made aren't sent.

| What | Status |
| --- | --- |
| Something sent doesn't fit its type | 422, with the reason |
| It breaks a rule | 409, with the name of the rule |
| An error in the program | 500. The visitor only sees `Something went wrong here`, and the terminal has the error |

The server goes on after all of these. To hear about them, and how long pages take, use [`--telemetry`](record-and-replay.md#telemetry). With `--rules mark`, broken rules and errors are only reported, and what the step did stays.

What a block did before it waited stays, if something goes wrong after that.

## Let Madi look for mistakes

[`madi try`](try.md) makes up requests, with values that fit the types. This is `orders.madi`, the shop without its pages:

```madi orders.madi
Order := type { count : Integer.from(1, 9) = 1 }
stock := Map.new([['green', 5], ['chai', 3]])

on(Get('/teas')) { json(stock) }
on(Post('/teas/{name}'), Order) { order, r |
    stock.set!(r.at('name'), stock.at(r.at('name')) - order.count)
    redirect('/teas')
}
never('sold more than there is') { stock.values.any? { left | left < 0 } }
```

```console
$ madi try --seed 1 --count 40 orders.madi
Error: - is for numbers, not Nil (line 6)
    POST /teas/1 {}
  madi replay orders.gibo

Broken rule: sold more than there is
    POST /teas/chai {"count":4}
  madi replay orders-2.gibo

```

It found that nobody thought of a tea that isn't there. Selling too much is refused while the server runs, but the shop could say so in a nicer way.

`madi replay --rules stop orders-2.gibo orders.madi` says whether a fix works.

## Recordings

`madi record teas.madi` saves the program and each request, with its reply:

```
visit 1798735580.780553 2 POST /teas/green
    content-type: application/x-www-form-urlencoded
    
    count=2&gift=on
sent 2 303
    location: /teas/green
```

`madi replay teas.gibo` does all of it again without a server, and checks that every reply is the same. `madi replay teas.gibo teas.madi` does it with changed code. And a [past](record-and-replay.md#a-past-as-a-value) can say what the stock was after the third request, or would have been without it.

- **It has what visitors sent**, so keep it as safe as the data itself, and tell them if they're people. Fields with names such as `password` or `token` are `{left out}`, also for the program, which can ask a [`Password`](#logins) a few things. Cookies, addresses of computers and headers that the program doesn't name aren't in it.
- `--last 60` keeps only the last hour or two, for a server that runs for long.
- `madi run` saves nothing, and forgets old steps. So its memory doesn't grow with the number of requests.

## For others to see

Only the same computer can visit it, unless you say `--everyone?`. `--port 8080` takes another port.

For a real website, put a server such as [Caddy](https://caddyserver.com) or nginx in front, which does HTTPS and passes requests on to `localhost:8000`. It has to pass on the `Host` header too, so that forms aren't taken for ones from another site. Caddy does that by itself.

## What's missing

- A limit on how often someone can try to log in.
- Cookies of your own, and `Secret` fields in a form.
- HTTPS without another server in front, WebSockets, and replies that come bit by bit.
- `past.with { on(...) { ... } }` for an address.
- It uses one processor. A small page takes about a millisecond, and a big one ten.
