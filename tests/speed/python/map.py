m = {}
i = 0
while i < 200000:
    k = str(i % 1000)
    m[k] = m.get(k, 0) + 1
    i = i + 1
print(len(m))
