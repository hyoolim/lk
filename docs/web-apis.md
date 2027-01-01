# Web APIs

Most services on the web say what they can do in a file, a spec in the form of [OpenAPI](https://www.openapis.org). `madi api` reads that, and writes a Madi file with a function for each call, and types for what goes in and what comes back. So nobody has to put addresses and JSON together by hand, and [`madi check`](check.md) and [editors](editors.md) know all of it.

This is a small spec, of a service that only has teas:

```yaml teas.yaml
openapi: 3.1.0
info: { title: Tea shop, version: '1' }
servers: [{ url: https://teas.example/v1 }]
security: [{ key: [] }]
components:
  securitySchemes:
    key: { type: http, scheme: bearer }
  schemas:
    Tea:
      type: object
      required: [name, color]
      properties:
        name: { type: string }
        color: { type: string, enum: [green, black] }
        picked: { type: string, format: date }
paths:
  /teas:
    get:
      operationId: teas/list
      summary: List the teas
      parameters: [{ name: limit, in: query, schema: { type: integer, minimum: 1 } }]
      responses:
        '200': { description: Teas, content: { application/json: { schema: { type: array, items: { $ref: '#/components/schemas/Tea' } } } } }
  /teas/{id}:
    get:
      operationId: teas/get
      summary: Get one of them
      parameters: [{ name: id, in: path, required: true, schema: { type: integer } }]
      responses:
        '200': { description: A tea, content: { application/json: { schema: { $ref: '#/components/schemas/Tea' } } } }
```

Without more, `madi api` lists the calls. With `--to`, it writes the file:

```console
$ madi api teas.yaml
teas_list  GET    /teas  List the teas
teas_get   GET    /teas/{id}  Get one of them
$ madi api teas.yaml --to teas.madi 2>&1
Wrote teas.madi with 2 calls and 2 types
```

A program uses that file like any other [module](language.md#files-and-libraries). `open` takes the function that sends requests, and the key:

```madi shop.madi
Teas := use('teas')
teas := Teas.open(Web@fetch, Environment.at('TEA_KEY') ||| '')
green := { | teas.teas_list(Teas.TeasList { limit = 10 }).keep { tea | tea.color == 'green' } }
```

What's in the path of a call is an argument of its own. Everything else is in a record with the name of the call, whether it goes into the address, a header or the body. Names stay as the service has them, if Madi can have such a name. So `madi check` finds what's wrong before anything is sent:

```madi wrong.madi
Teas := use('teas')
teas := Teas.open(Web@fetch, 'key')
teas.teas_get('5')
teas.teas_list(Teas.TeasList { limt = 10 })
```

```console
$ madi check wrong.madi
wrong.madi:3: id in teas_get must be an Integer, not '5'
wrong.madi:4: TeasList has no limt. Did you mean limit?
```

## Real services

A spec can be an address. Most are big, so say which calls you want. `*` stands for anything:

```
madi api https://raw.githubusercontent.com/github/rest-api-description/main/descriptions/api.github.com/api.github.com.json \
    --only 'issues_*' --only repos_get --to github.madi
```

```
GitHub := use('github')
github := GitHub.open(Web@fetch, Environment.at('GITHUB_TOKEN'))
issue := github.issues_create('octocat', 'hello-world', GitHub.IssuesCreate { title = 'Out of tea', labels = ['urgent'] })
issue.number
```

Keep the written file with your code, and don't change it by hand. Its first lines have the command, so this writes it again from the newest spec, and `git diff` shows what the service changed:

```
madi api github.madi
madi api github.madi --only repos_list_for_user      # also with one more call
```

It's a file, and not read from the spec when the program starts, so that nothing can change while nobody looks. It also means that a [recording](record-and-replay.md) has it, and that a program starts without asking anyone.

These say what they can do with OpenAPI, and a whole file for each of them was written and checked in January 2027:

| Service | Spec |
| --- | --- |
| Algolia | [`algolia/api-clients-automation`](https://github.com/algolia/api-clients-automation/tree/main/specs/bundled) |
| Cloudflare | [`cloudflare/api-schemas`](https://github.com/cloudflare/api-schemas). It has over 32 MB, so download it first and use `--only`. A whole file was written too, which takes 4 GB of memory, but only the part for DNS was checked |
| Datadog | [`DataDog/datadog-api-client-go`](https://github.com/DataDog/datadog-api-client-go/tree/master/.generator/schemas) |
| Discord | [`discord/discord-api-spec`](https://github.com/discord/discord-api-spec) |
| Elasticsearch | [`elastic/elasticsearch-specification`](https://github.com/elastic/elasticsearch-specification/tree/main/output/openapi) |
| GitHub | [`github/rest-api-description`](https://github.com/github/rest-api-description) |
| GitLab | [`doc/api/openapi`](https://gitlab.com/gitlab-org/gitlab/-/tree/master/doc/api/openapi) in GitLab itself. Its replies often differ from it, so use `--nullable` |
| Grafana | [`public/openapi3.json`](https://github.com/grafana/grafana/blob/main/public/openapi3.json) in Grafana itself |
| InfluxDB | [`influxdata/openapi`](https://github.com/influxdata/openapi) |
| Meilisearch | [`meilisearch/open-api`](https://github.com/meilisearch/open-api) |
| Notion | [`makenotion/notion-mcp-server`](https://github.com/makenotion/notion-mcp-server/blob/main/scripts/notion-openapi.json), which has a part of it |
| Okta | [`okta/okta-management-openapi-spec`](https://github.com/okta/okta-management-openapi-spec) |
| Ollama | [`docs/openapi.yaml`](https://github.com/ollama/ollama/blob/main/docs/openapi.yaml) in Ollama itself |
| OpenAI | [`openai/openai-openapi`](https://github.com/openai/openai-openapi) |
| OpenRouter | [`OpenRouterTeam/typescript-sdk`](https://github.com/OpenRouterTeam/typescript-sdk/blob/main/.speakeasy/in.openapi.yaml) |
| PayPal | [`paypal/paypal-rest-api-specifications`](https://github.com/paypal/paypal-rest-api-specifications) |
| Pinecone | [`pinecone-io/pinecone-api`](https://github.com/pinecone-io/pinecone-api) |
| Qdrant | [`docs/redoc`](https://github.com/qdrant/qdrant/tree/master/docs/redoc) in Qdrant itself |
| Resend | [`resend/resend-openapi`](https://github.com/resend/resend-openapi) |
| SendGrid | [`twilio/sendgrid-oai`](https://github.com/twilio/sendgrid-oai) |
| Sentry | [`getsentry/sentry-api-schema`](https://github.com/getsentry/sentry-api-schema) |
| Slack | [`slackapi/slack-api-specs`](https://github.com/slackapi/slack-api-specs), which is old |
| Snowflake | [`snowflakedb/snowflake-rest-api-specs`](https://github.com/snowflakedb/snowflake-rest-api-specs) |
| Stripe | [`stripe/openapi`](https://github.com/stripe/openapi) |
| Supabase | [`api_v1_openapi.json`](https://github.com/supabase/supabase/blob/master/apps/docs/spec/api_v1_openapi.json) in Supabase itself |
| Turso | [`tursodatabase/turso-docs`](https://github.com/tursodatabase/turso-docs/blob/main/api-reference/openapi.json) |
| Twilio | [`twilio/twilio-oai`](https://github.com/twilio/twilio-oai) |
| Typesense | [`typesense/typesense-api-spec`](https://github.com/typesense/typesense-api-spec) |
| Vault | [`hashicorp/vault-client-go`](https://github.com/hashicorp/vault-client-go/blob/main/openapi.json), or what your own Vault says at `/v1/sys/internal/specs/openapi` |

`madi api` also reads Swagger 2, which came before OpenAPI, and what Google has for its services, such as `https://www.googleapis.com/discovery/v1/apis/pubsub/v1/rest`. A spec can be in JSON or [YAML](library.md#yaml), and in several files.

Amazon has a form of its own, [Smithy](https://smithy.io), which it doesn't read. Linear, Shopify and New Relic have GraphQL, where a request says which fields it wants.

## When a reply is something else

A reply is checked while it's read. If it isn't what the spec says, that's an error right there, and not somewhere later where a `Nil` surprises the program. New fields are fine, and so are new choices for a text and new kinds of records, since services add those all the time. A kind that the file doesn't know is a [`Map`](library.md#map).

Some specs are wrong. Then the error says what to do about it:

```
get_project got something else than its spec says: namespace.parent_id in the JSON must be an Integer, not Nil.
If that's how it is, write the file again with --field 'Namespace.parent_id=Integer?', or with --nullable to let
every field be Nil
```

- `--field 'Issue.body=String?'` says what a field is instead, and `--field 'issues_get=Map'` what a call gives.
- `--nullable` lets every field of a reply be `Nil`, for a spec that forgets to say so in many places.

Both are written down in the file, so they stay when it's written again. What you send is checked more strictly, before it leaves: a choice has to be one that the spec has.

If the service says no, that's an error too, with its reason if it gave one:

```madi refused.madi
Teas := use('teas')

# Stands in for the service, as in a test
answer := { request | Web.Reply { status = 404, body = '{"message": "There is no such tea"}' } }
teas := Teas.open(@answer, 'key')
find := { id |
    rescue { e : API.Failed | e.status == 404 ? { writeLine(e.message) } ! { raise(e) } }
    teas.teas_get(id)
}
find(5)
```

```console
$ madi refused.madi
teas_get got 404: There is no such tea
```

An `API.Failed` has the `status`, the whole `reply`, and the name of the `call`. The status is 0 if there was no answer.

## In a recorded program

There, `fetch` is the function that sends requests, and the key is a [secret](record-and-replay.md#secrets):

```madi steps.madi
Teas := use('teas')
teas := Teas.open(@fetch, secret('TEA_KEY'))
on('find') { id |
    rescue { e : API.Failed | writeLine(e.message) }
    writeLine(teas.teas_get(id.toInteger).name)
}
```

```
madi record --web https://teas.example --secret TEA_KEY steps.madi
```

- The recording has the requests and replies, and a replay sends nothing. It never has the key, only its name.
- [`madi try`](try.md) makes up replies that fit the types, and others that say no. So it finds what the program does with a field that's `Nil`.
- If a reply has a key in it, as from a login, `madi api` says so. `--field 'Login.access_token=Secret'` keeps it out of the recording, and the program can still send it.

## Good to know

- `teas.api.server = 'http://localhost:8080'` asks another server, such as one in a [container](library.md#container). `teas.api.headers.push!(['X-Team', 'kitchen'])` adds a header to every call.
- `Nil` leaves a field out. `API.Null` sends `null`, to take something away. The types say where that's possible.
- A service with a user and password has both in `open`, as in `Twilio.open(Web@fetch, user, password)`.
- `~teas.teas_list()` [goes on](language.md#doing-more-than-one-thing-at-once) while the service answers.
- What sends files isn't written, and `madi api` says so. Neither is a reply that comes [bit by bit](library.md#replies-bit-by-bit): those calls give the whole text at the end.
- A call only sends one request. There's nothing that waits and tries again, or that asks for the next page.
- The file for all of GitHub has 1.4 MB. It loads in 0.1 seconds, but `madi check` takes 9, so `--only` is worth it.
