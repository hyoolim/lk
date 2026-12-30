# Why Madi

A platypus is a platypus. How we classify it has changed, and may change again as we understand the world better. The animal never noticed.

I think programs should work like that. The nature of a thing doesn't change. How we look at it and what we call it does.

## Data first

I design the data first, and how it relates to other data. Then I layer behavior on top. So in Madi, data is the source of truth, and a type is a view: one way to read it.

Take a tomato. A botanist sees a fruit, because it has seeds. A cook sees a vegetable, because it goes in the salad and not in the pie. A shop sees a price and a weight. They're all looking at the same tomato, and none of them owns it. If it gets lighter, it's lighter for everyone.

<!-- What the example needs, since examples run as tests
```madi
Fruit := type { seeds : Integer, weight : Float }
Vegetable := type { weight : Float, goes_with : String = 'basil' }
Product := type { weight : Float, per_kilo : Float = 4.0 }
Product.extend { .price := { | .weight * .per_kilo } }
tomato := JSON.read('{"seeds": 120, "weight": 0.25}')
```
-->

```madi
tomato.as(Fruit).seeds
tomato.as(Vegetable).goes_with     # => 'basil'
tomato.as(Product).price           # Made from the weight
```

## What happened is data too

A click is data. So is a reply from the web, and the time it came. If you keep them, you can go back to any moment and look again.

That's where the name comes from. *Madi* (마디) is a joint, as in bamboo, or a bar of music. Time has joints as well, and you can go back to any of them.

## So is code

Code is one more kind of data, so you should be able to look at it and change it like the rest. Put the two together and you can ask a question that most languages can't answer: what would have happened if the code had been different?

## What follows from this

When there's a choice to make about the language, these come first:

- Data doesn't belong to a type. A new view shouldn't need a change to the data, or to the other views.
- What happened is kept, and can be looked at again.
- Behavior is a layer on top, and can be replaced.
- If something can be an ordinary function, it shouldn't be syntax. `if` and `while` already are.

## Who it's for

Me, mostly. I started this to learn how a language is made.
