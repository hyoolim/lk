local parts = {}
for i = 0, 1499 do
    parts[#parts + 1] = '{"id": ' .. i .. ', "name": "item \\"' .. (i * 7919 % 1000) .. '\\"", "price": ' .. (i % 50) ..
        '.25, "tags": ["red", "large"], "open": true, "more": null}'
end
local text = '[' .. table.concat(parts, ',\n ') .. ']'
local pos = 1
local size = #text

-- Characters are numbers, since that's how parsers in Lua do it. text:sub(pos, pos) would make a string for each
local SPACE, NEWLINE, QUOTE, BACKSLASH, COMMA = (' \n"\\,'):byte(1, -1)
local OPEN, CLOSE, OPEN_LIST, CLOSE_LIST, T, F, N = ('{}[]tfn'):byte(1, -1)
local ENDS = { [COMMA] = true, [CLOSE] = true, [CLOSE_LIST] = true, [SPACE] = true }

local function skip()
    while pos <= size and (text:byte(pos) == SPACE or text:byte(pos) == NEWLINE) do
        pos = pos + 1
    end
end

local function word()
    pos = pos + 1
    local start = pos
    local escaped = false
    while text:byte(pos) ~= QUOTE do
        if text:byte(pos) == BACKSLASH then
            pos = pos + 1
            escaped = true
        end
        pos = pos + 1
    end
    local s = text:sub(start, pos - 1)
    pos = pos + 1
    if escaped then return (s:gsub('\\"', '"')) end
    return s
end

local function number()
    local start = pos
    while pos <= size and not ENDS[text:byte(pos)] do
        pos = pos + 1
    end
    return tonumber(text:sub(start, pos - 1))
end

local function value()
    skip()
    local c = text:byte(pos)
    if c == QUOTE then
        return word()
    elseif c == OPEN then
        local m = {}
        pos = pos + 1
        skip()
        while text:byte(pos) ~= CLOSE do
            skip()
            local k = word()
            skip()
            pos = pos + 1
            m[k] = value()
            skip()
            if text:byte(pos) == COMMA then pos = pos + 1 end
        end
        pos = pos + 1
        return m
    elseif c == OPEN_LIST then
        local items = {}
        pos = pos + 1
        skip()
        while text:byte(pos) ~= CLOSE_LIST do
            items[#items + 1] = value()
            skip()
            if text:byte(pos) == COMMA then pos = pos + 1 end
        end
        pos = pos + 1
        return items
    elseif c == T then
        pos = pos + 4
        return true
    elseif c == F then
        pos = pos + 5
        return false
    elseif c == N then
        pos = pos + 4
        return nil
    end
    return number()
end

local items = value()
local sum = 0
for _, item in ipairs(items) do sum = sum + item.id end
print(size .. ' ' .. #items .. ' ' .. items[8].name .. ' ' .. sum)
