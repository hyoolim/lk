local P = {}
P.__index = P

function P.new(x, y)
    return setmetatable({ x = x, y = y }, P)
end

function P:plus(o)
    return P.new(self.x + o.x, self.y + o.y)
end

local a = P.new(1, 2)
local b = P.new(2, 3)
local i = 0
while i < 200000 do
    a = a:plus(b)
    i = i + 1
end
print(a.x)
