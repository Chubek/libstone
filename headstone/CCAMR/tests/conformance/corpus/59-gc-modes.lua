local previous = collectgarbage("incremental", nil, "104", 10)
assert(previous == "generational")
assert(collectgarbage("incremental") == "incremental")
assert(collectgarbage("setstepmul", 103) == 104)
assert(collectgarbage("setstepmul", 100.0) == 100)
assert(not pcall(collectgarbage, "step", 1.5))
assert(not pcall(collectgarbage, "stepsize", 3))
assert(collectgarbage("stop") == 0)
assert(not collectgarbage("isrunning"))
assert(collectgarbage("generational", 20, 100) == "incremental")
assert(collectgarbage("generational") == "generational")

local weak = setmetatable({}, {__mode = "kv"})
local strong = {}
collectgarbage()
strong[1] = {23}
weak.a = {}
weak.b = "strings survive weak tables"
assert(collectgarbage("step", 0) == false)
assert(weak.a == nil and weak.b == "strings survive weak tables")
assert(strong[1][1] == 23 and not collectgarbage("isrunning"))

local make_key, make_value
local function make_cycle()
    local key = {}
    local value = {key}
    return key, value
end
local map = setmetatable({}, {__mode = "k"})
make_key, make_value = make_cycle()
map[make_key] = make_value
make_value = nil
collectgarbage()
assert(map[make_key][1] == make_key)
make_key = nil
collectgarbage()
assert(next(map) == nil)
assert(collectgarbage("incremental") == "generational")
assert(collectgarbage("step", 20000))
assert(not collectgarbage("isrunning"))
assert(collectgarbage("restart") == 0)
assert(collectgarbage("isrunning"))

local calls = {}
local function finalizer_case()
    local mt = {__gc = function() calls[1] = "stale" end}
    local victim = setmetatable({}, mt)
    map[victim] = "still a weak key"
    weak[victim] = victim
    mt.__gc = function(v)
        assert(collectgarbage("collect") == nil)
        assert(map[v] == "still a weak key" and weak[v] == nil)
        calls[1] = "current"
        error("does not escape the collector")
    end
end
finalizer_case()
collectgarbage()
assert(calls[1] == "current")
collectgarbage()
assert(next(map) == nil)
print("GC modes and weak tables")

-- Explicit positive steps simulate allocation even while automatic GC is
-- stopped. Compare completion order; absolute work units are heap-specific.
collectgarbage("incremental", 200, 100, 13)
collectgarbage("stop")
local function steps_to_collect(kib)
    collectgarbage()
    local live = {}
    for i = 1, 100 do
        live[i] = {{}}
        local garbage = {}
    end
    local before = collectgarbage("count")
    local steps = 1
    while not collectgarbage("step", kib) do steps = steps + 1 end
    assert(collectgarbage("count") < before and live[100][1])
    return steps
end
assert(steps_to_collect(10) < steps_to_collect(2))
assert(steps_to_collect(20000) == 1)
assert(collectgarbage("step", 20000) and not collectgarbage("isrunning"))
collectgarbage("restart")
