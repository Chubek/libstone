local t = setmetatable({}, {__mode = "kv"})
collectgarbage()
local baseline = collectgarbage("count")
t[string.rep("a", 262144)] = 25
t[string.rep("b", 262144)] = {}
collectgarbage()
local retained = collectgarbage("count") - baseline
assert(retained >= 256 and retained < 512)
local key, value = next(t)
assert(key == string.rep("a", 262144) and value == 25)
assert(next(t, key) == nil)
t[key] = nil
collectgarbage()
assert(next(t, key) == nil)  -- traversal can resume at the deleted key
t[key] = 26
assert(next(t, key) == nil)  -- prefer the reinserted live entry to its old cursor
t[key] = nil
key = nil
collectgarbage()
assert(next(t) == nil and collectgarbage("count") < baseline + 8)
