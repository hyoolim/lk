-- Lua has no map or filter, so these are loops, as someone would write them
local numbers = {}
local i = 0
while i < 200000 do
    numbers[#numbers + 1] = i
    i = i + 1
end
local doubled = {}
for at, v in ipairs(numbers) do
    doubled[at] = v * 2
end
local kept = {}
for _, v in ipairs(doubled) do
    if v % 3 == 0 then kept[#kept + 1] = v end
end
print(#kept)
