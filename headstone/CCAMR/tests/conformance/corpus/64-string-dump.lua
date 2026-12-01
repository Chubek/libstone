local build = assert(load([[local x = ...; return function(y, ...) return x+y, ... end]], '=dump-fixture'))
local debug_chunk = string.dump(build)
for _, strip in ipairs({false, true, 0}) do
    local chunk = string.dump(build, strip)
    assert(chunk:sub(1, 4) == '\27Lua')
    assert((#chunk < #debug_chunk) == not not strip)
    local f = assert(load(chunk, nil, 'b'))(40)
    local a, b = f(2, 'ok')
    print(a, b)
end
print((pcall(string.dump, print)), (pcall(string.dump, 1)))

-- Open arguments/results must survive another call, a list constructor, and
-- fixed prefixes even when the producer returns nil or no results.
local function nested(...)
    local function pass(...) return ... end
    local t = {n = select('#', ...), pass('first', pass(...))}
    local sum = 0
    for i = 1, t.n do sum = sum + i end
    local label = ('%s:%d'):format(t[1], sum)
    return label, pass(t.n, ...)
end
local roundtrip = assert(load(string.dump(nested), nil, 'b'))
print(roundtrip())
print(roundtrip(nil, 7, nil))
