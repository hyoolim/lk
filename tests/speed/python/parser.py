parts = [
    '{"id": ' + str(i) + ', "name": "item \\"' + str(i * 7919 % 1000) + '\\"", "price": ' + str(i % 50) +
    '.25, "tags": ["red", "large"], "open": true, "more": null}'
    for i in range(1500)
]
text = '[' + ',\n '.join(parts) + ']'
pos = 0
size = len(text)


def skip():
    global pos
    while pos < size and (text[pos] == ' ' or text[pos] == '\n'):
        pos += 1


def word():
    global pos
    pos += 1
    start = pos
    escaped = False
    while text[pos] != '"':
        if text[pos] == '\\':
            pos += 1
            escaped = True
        pos += 1
    s = text[start:pos]
    pos += 1
    return s.replace('\\"', '"') if escaped else s


def number():
    global pos
    start = pos
    dot = False
    while pos < size and text[pos] not in ',]} ':
        if text[pos] == '.':
            dot = True
        pos += 1
    s = text[start:pos]
    return float(s) if dot else int(s)


def value():
    global pos
    skip()
    c = text[pos]
    if c == '"':
        return word()
    elif c == '{':
        m = {}
        pos += 1
        skip()
        while text[pos] != '}':
            skip()
            k = word()
            skip()
            pos += 1
            m[k] = value()
            skip()
            if text[pos] == ',':
                pos += 1
        pos += 1
        return m
    elif c == '[':
        items = []
        pos += 1
        skip()
        while text[pos] != ']':
            items.append(value())
            skip()
            if text[pos] == ',':
                pos += 1
        pos += 1
        return items
    elif c == 't':
        pos += 4
        return True
    elif c == 'f':
        pos += 5
        return False
    elif c == 'n':
        pos += 4
        return None
    return number()


items = value()
print(size, len(items), items[7]['name'], sum(item['id'] for item in items))
