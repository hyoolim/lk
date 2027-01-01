# Databases and queues

Madi can talk to these by itself, without installing anything else:

| | Address | For |
| --- | --- | --- |
| [`Postgres`](#postgres) | `postgres://` | PostgreSQL from version 9.5, and others with the same protocol, such as Neon, Supabase and CockroachDB |
| [`MySQL`](#mysql-and-mariadb) | `mysql://`, `mariadb://` | MySQL from version 5.6, MariaDB, and others with the same protocol |
| [`Redis`](#redis) | `redis://`, `rediss://` | Redis, Valkey, and others with the same protocol |
| [`Mongo`](#mongodb) | `mongodb://` | MongoDB from version 3.6, and others with the same protocol |
| [`SqlServer`](#sql-server) | `sqlserver://`, `sqlservers://` | Microsoft SQL Server from version 2012, and Azure SQL |
| [`Rabbit`](#rabbitmq) | `amqp://`, `amqps://` | RabbitMQ, and others with AMQP 0-9-1 |
| [`MQTT`](#mqtt) | `mqtt://`, `mqtts://` | Mosquitto and others with MQTT 3.1.1, which many smart devices use |
| [`Kafka`](#kafka) | `kafka://`, `kafkas://` | Kafka, and others with the same protocol |

They're only loaded by programs that use them, so others start as fast as before. [`Database`](library.md#database) has SQLite, and [`AI`](library.md#ai) asks models.

## All of them

- **The address has everything**, as in `redis://user:password@host:6379/2`. Write special characters in a password with `%`, as in `p%40ss` for `p@ss`, or use `Address.encode`. Errors never show the address, but keep it out of the program anyway and get it from `Environment.at('SHOP_REDIS')`.
- **The second address of each is encrypted**, and for MongoDB that's `?tls=true` at the end, for Postgres `?sslmode=require`, and for MySQL `?ssl-mode=required`. It checks who the server is. If your company has its own certificates, give a file with those to trust: `Redis.open(address, 'ca.pem')`. `Redis.open(address, Connection.Unchecked)` encrypts without checking, so someone on the way could pretend to be the server.
- **`open` doesn't wait.** The first question connects. If the connection breaks, that question is an error, and the next one connects again. Nothing is ever sent twice without you asking for it.
- **One is enough for a whole program.** Calls with [`~`](language.md#doing-more-than-one-thing-at-once) take turns on it. What waits for messages has a connection for itself.
- **Values go in as they are:** text and numbers as text, a `Date` as `2026-12-31`, and records, maps and lists as [JSON](library.md#json). Say the type to get them back, and it's checked.
- **If the server says no, that's an error of its own**, such as `Redis.Refused`. It has a `message`, and a `code` if the server sent one.
- **`close!`** ends the connection.

What waits for messages is the same everywhere too:

| | |
| --- | --- |
| `next(time)` | Waits for a message, and gives `Nil` if none came in that [time](library.md#duration) |
| `each { message \| ... }` | Calls the block with each message, until `close!` |
| `done(message)` | Says that nobody needs it anymore. Without that, it comes again, maybe to another program. Redis doesn't have this, and forgets messages right away |
| `close!` | Stops waiting |

A message has `text`, and `read(Type)` gives what's in it as a type. Call `done` after the work and not before it. Since a program can stop right between the two, **the same message can come twice**, and the work has to be fine with that.

## Postgres

It has the same methods as [`Database`](library.md#database): `run`, `all`, `first`, `add` and `change`.

```
shop := Postgres.open('postgres://user:password@localhost:5432/shop')
shop.add('orders', Order { tea = 'chai', count = 2 })                       # => 1
shop.all(Order, 'select * from orders where tea = ?', 'chai')
shop.change { shop.run('delete from orders'); shop.add('log', entry) }
```

- **Use `?sslmode=require` outside of your own network.** It checks who the server is too. Without it, others can read the data, but not the password.
- SQL is written as Postgres wants it, with a `?` for each value, or `$1` and so on. The operator `?` of JSON is written `??`.
- **Lists are arrays**, as in `all(Order, 'select * from orders where id = any(?)', [1, 2])`. Bytes, yes or no and JSON work too.
- A `numeric` comes as text if the type is `Map`, since a `Float` isn't exact. With a field of the type `Decimal` or `Number` it's that. Dates and times become a `Date` or `Time` in the same way.
- `add` gives the value of the column `id`, or of the first one if that's a whole number. Otherwise it's `Nil`, as `id` is after a `run` without `returning id`.
- Errors are a `Postgres.Refused`, and its `code` is the [one of Postgres](https://www.postgresql.org/docs/current/errcodes-appendix.html), such as `'23505'` for a second row with the same key. In a `change`, you can go on after an error that you `rescue`, which Postgres alone doesn't allow.
- While a `change` goes on, the whole program waits for the server, so that nothing else gets in between. Keep them short.
- **Messages:** `shop.notify('orders', order)` sends one to those who wait now, or at the end of the `change`. `shop.listen('orders', 'stock')` waits for them, and they have a `channel`.
- `?timeout=5` at the end of the address is how many seconds a question may take. It's 30 without it.

A program with `on` gets it as its `database`, and a refused step leaves nothing in there:

```sh
madi record --database postgres://localhost/shop shop.madi
```

See [Other services](record-and-replay.md#other-services) for what's in the recording then.

## MySQL and MariaDB

```
shop := MySQL.open('mysql://user:password@localhost:3306/shop')
shop.add('orders', Order { tea = 'chai', count = 2 })                       # => 1
shop.all(Order, 'select * from orders where tea = ?', 'chai')
```

Most is the same as for [Postgres](#postgres), also `madi record --database mysql://...`, with the SQL of MySQL. What's different:

- **Use `?ssl-mode=required` outside of your own network.** Without it, the connection is encrypted if the server can, but nobody checks who the server is. `disabled` is for none at all. `required` checks as much as `verify_identity` does.
- **Times are in UTC.** MySQL doesn't keep a time zone with a time, so a `Time` is changed to UTC, and every `datetime` and `timestamp` is read as that. `now()` gives UTC too.
- Lists and maps are JSON. A `boolean` is a number in MySQL, and a field of the type `Boolean` makes `True` or `False` of it.
- `add` gives the number of an `auto_increment` column, or `Nil` if there's none.
- Errors are a `MySQL.Refused`, and its `code` is the [number of MySQL](https://dev.mysql.com/doc/mysql-errors/en/server-error-reference.html), such as `1062` for a second row with the same key.
- **`create table` and the like can't be undone.** MySQL keeps them right away, with all that the `change` or the step did before.

## Redis

```
shop := Redis.open('redis://localhost:6379')
Tea := type { name : String, price : Number }

shop.set('tea:1', Tea { name = 'Sencha', price = 4 }, 10.min)
shop.get(Tea, 'tea:1').name         # => 'Sencha'
shop.run('incr', 'visits')          # => 1
```

| Method | What it does |
| --- | --- |
| `get(Type, key)` | The value, or `Nil` if there's none |
| `set(key, value[, time])` | Keeps a value, or only for so long |
| `add?(key, value[, time])` | Keeps it only if there's none yet, and says whether it did. With a time, that's a lock that opens by itself |
| `delete(keys...)` | Says how many there were |
| `keys(pattern)` | The names of those like `'tea:*'`. It doesn't hold up others, but looks at all of them |
| `run(command, values...)` | Any [command](https://redis.io/docs/latest/commands/), and gives its answer |
| `run_all(commands)` | Sends a list such as `[['incr', 'a'], ['get', 'b']]` at once, which is much faster than one after another |
| `run_together(commands)` | The same, but nothing of others comes in between |
| `publish(channel, value)` | Sends a message to those who listen now, and says how many that are |
| `listen(channels...)` | Waits for messages. `'orders.*'` is for all that begin like that. They have a `channel` |

## MongoDB

```
shop := Mongo.open('mongodb://localhost:27017/shop')
Tea := type { id : Mongo.Id?, name : String, price : Number }

shop.add('teas', Tea { name = 'Sencha', price = 4 })
shop.all(Tea, 'teas', '{price: {$gt: ?}}', 3)
shop.update('teas', '{name: ?}', '{$inc: {price: ?}}', 'Sencha', 1).changed     # => 1
```

| Method | What it does |
| --- | --- |
| `add(collection, record)` | Adds a record or `Map`, and gives its id |
| `add_all(collection, records)` | Adds a list at once, and gives their ids |
| `all(Type, collection[, query, values...])` | A list with what it finds |
| `first(Type, collection, query, values...)` | Only the first, or `Nil` if there's none |
| `count(collection[, query, values...])` | How many there are |
| `update(collection, query, change, values...)` | Changes all that it finds. Gives how many it `found`, and how many are `changed` |
| `update_or_add(collection, query, change, values...)` | The same, but adds one if there's none, and gives its `id` |
| `delete(collection, query, values...)` | Deletes all that it finds, and says how many |
| `run(command, values...)` | Any [command](https://www.mongodb.com/docs/manual/reference/command/), such as `'{listCollections: 1}'`, and gives the answer as a `Map` |

- **Values go in through `?`**, and never in the text. With `{` in double quotes you'd have to write `\{` anyway, so use single ones.
- A query in brackets is a list of steps: `shop.all(Map, 'teas', '[{$match: {price: {$lt: ?}}}, {$sort: {name: 1}}]', 10)`.
- The field `id` is MongoDB's `_id`. Without one it makes a `Mongo.Id`. Fields that are `Nil` are left out.
- A `Time`, a `Date`, a `Decimal` and bytes are what MongoDB has for them, so it can compare them.
- For a group of servers, list some of them: `mongodb://one:27017,two:27017/shop`. It finds the one that takes changes.
- `mongodb+srv://` doesn't work yet, since Madi can't look those up. MongoDB Atlas also shows an address with `mongodb://` for older programs. There are no transactions, and logins are `SCRAM-SHA-256` or `SCRAM-SHA-1`.

## SQL Server

It has the same methods as [`Database`](library.md#database): `run`, `all`, `first`, `add` and `change`.

```
shop := SqlServer.open('sqlservers://sa:password@localhost:1433/shop')
shop.add('orders', Order { tea = 'chai', count = 2 })                       # => 1
shop.all(Order, 'select * from orders where tea = ?', 'chai')
shop.change { shop.run('delete from orders'); shop.add('log', entry) }
```

- **Use `sqlservers://`**, since `sqlserver://` sends the password in a way that anyone in between can read. Azure only takes the encrypted one.
- SQL is written as SQL Server wants it, such as `select top 10 * from orders`, with a `?` for each value.
- A `decimal` or `money` comes as text if the type is `Map`, since a `Float` isn't exact. With a field of the type `Decimal` or `Number` it's that. Dates and times become a `Date` or `Time` in the same way.
- `add` gives the value of the `identity` column, or 0 if the table has none. For `run`, the `id` is always 0.
- Errors are a `SqlServer.Refused`, and its `code` is the number from SQL Server, such as 2627 for a second row with the same key.
- While a `change` goes on, the whole program waits for the server, so that nothing else gets in between. Keep them short.
- In a [recorded program](record-and-replay.md#other-services), rules and drawing can ask what begins with `select` or `with`.
- Logins are those of SQL Server with a password, and not the ones of Windows or Azure. Columns of the kinds `sql_variant`, `geography` and `hierarchyid` have to be asked for as text, as in `cast(place as nvarchar(max))`.

## RabbitMQ

```
shop := Rabbit.open('amqp://guest:guest@localhost:5672')
shop.make_queue('orders')
shop.send('orders', Order { tea = 'chai' })

orders := shop.listen('orders')
orders.each { message |
    cook(message.read(Order))
    orders.done(message)
}
```

| Method | What it does |
| --- | --- |
| `make_queue(queue[, settings])` | Makes one unless it's there, and says how many messages it has. It's kept on the disk. `settings` is a `Map`, as for `'x-message-ttl'` |
| `send(queue, value[, headers])` | Puts a message into a queue. After this, RabbitMQ has it. No such queue is an error |
| `listen(queue[, most])` | Waits for messages. It gets one at a time, or up to `most` before it's done with them, which is faster |
| `make_exchange(exchange, kind)` | Makes an exchange, which gives its messages to queues. `kind` is `'direct'`, `'fanout'`, `'topic'` or `'headers'` |
| `bind(queue, exchange, key)` | Lets a queue get what's sent to an exchange with that key, such as `'tea.*'` |
| `publish(exchange, key, value[, headers])` | Sends a message to an exchange. If no queue gets it, that's an error |
| `count(queue)`, `empty(queue)`, `delete(queue)` | How many messages it has. `empty` deletes those, and `delete` the queue too |

What `listen` gives also has `again(message)`, which puts it back into the queue, and `refuse(message)` for one that nobody can do anything with. It's gone then, or in the exchange that `'x-dead-letter-exchange'` says. A message has `key`, `exchange`, `headers` and `again?`, which says that it may have come before.

## MQTT

```
home := MQTT.open('mqtt://localhost:1883')
home.publish('kitchen/heat', 21.5)

news := home.listen('kitchen/+')
news.next(5.s).read(Number)
```

| Method | What it does |
| --- | --- |
| `publish(topic, value)` | Sends a message to those who listen. After this, the server has it |
| `keep(topic, value)` | The same, and those who listen later get the last one too. An empty text removes it |
| `listen(topics...)` | Waits for messages. In a topic, `+` stands for any one part, and `#` at the end for all that's left |
| `listen_as(name, topics...)` | The same, but the server keeps what comes while this program isn't there, and what it wasn't `done` with. Each program needs another name |

A message has a `topic`, `kept?` and `again?`.

## Kafka

```
shop := Kafka.open('kafka://one:9092,two:9092')
shop.make_topic('orders', 3)
shop.send('orders', 'ann', Order { tea = 'chai' })

orders := shop.listen_as('kitchen', 'orders')
orders.each { message |
    cook(message.read(Order))
    orders.done(message)
}
```

| Method | What it does |
| --- | --- |
| `send(topic[, key], value)` | Sends a message. After this, Kafka has it. Messages with the same key stay in order |
| `send(topic, key, value, headers)` | The same with a `Map` of headers. The key can be `Nil` |
| `send_all(topic, values)` | Sends a list at once, or a `Map` with keys, which is much faster than one after another |
| `listen(topics...)` | Waits for messages that are sent from now on |
| `listen_from_start(topics...)` | Gets all that are still there, and then waits for more |
| `listen_as(group, topics...)` | The same for a group of programs, where each message goes to one of them. The group goes on where it was `done`, which also counts for all before that one in the same part |
| `make_topic(topic[, parts[, settings]])` | Makes a topic. As many programs of a group as it has `parts` can work at once. `settings` is a `Map`, as for `'retention.ms'` |
| `delete_topic(topic)` | |

- A message has `topic`, `key`, `headers`, `time`, `part`, and `place`, which counts up in each part. Its `text` is `Nil` if it only says that the key is gone.
- Logins are `SCRAM-SHA-256`, or what the address says at its end, `?mechanism=SCRAM-SHA-512` or `?mechanism=PLAIN`. The last one sends the password as it is, so Madi only does that by itself if it's encrypted.
- It reads messages that are packed with gzip or not at all, and sends them without. For others, there's an error that says so.
- A program in a group that takes longer than 45 seconds for a message loses its place, and another one gets that message. `done` says so with an error then.

## Testing

[`Container`](library.md#container) has all of them ready, such as `Container.start(Container.kafka)`, so a test can use real ones.

Without one, `asking` gives the same object, and your block answers for the server. It gets what would be sent, which for Redis is a list of commands:

```madi
asked := []
shop := Redis.asking { commands | asked.push!(commands.at(0)); ['OK'] }
shop.set('tea:1', 'Sencha')
asked                               # => [['SET', 'tea:1', 'Sencha']]
```

Programs with `on` get them from [`service`](record-and-replay.md#other-services), so that a recording can keep what they answer. There, [messages are steps](record-and-replay.md#messages-of-a-queue), and `listen('orders', Order)` says what they are.
