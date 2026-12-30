class P:
    def __init__(self, x, y):
        self.x = x
        self.y = y

    def plus(self, o):
        return P(self.x + o.x, self.y + o.y)


a = P(1, 2)
b = P(2, 3)
i = 0
while i < 200000:
    a = a.plus(b)
    i = i + 1
print(a.x)
