local m = {}
local i = 0
while i < 200000 do
    local k = tostring(i % 1000)
    m[k] = (m[k] or 0) + 1
    i = i + 1
end

-- A table doesn't know how many keys it has
local size = 0
for _ in pairs(m) do size = size + 1 end
print(size)
