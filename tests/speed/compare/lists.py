numbers = []
i = 0
while i < 200000:
    numbers.append(i)
    i = i + 1
print(len([v for v in [v * 2 for v in numbers] if v % 3 == 0]))
