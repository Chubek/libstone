local env = {offset = 10}
local make = assert(load("local n = ...; return function(d) n = n+d; return n+offset end",
                         "=loaded", "t", env))
local next_value = make(20)
make = nil
collectgarbage("collect")
print(next_value(3), next_value(4), env.offset)

local parts = {"ret", "urn ", 20, "+22", ""}
local i = 0
local chunk = assert(load(function() i = i+1; return parts[i] end))
print(chunk(), i, select("#", load("return 1")))

local fn, message = load("return 1", nil, "b")
print(fn == nil, type(message), message:find("text chunk") ~= nil)
local bad, err = load("\nlocal =", "=invalid")
print(bad == nil, err:find("invalid:2:", 1, true) ~= nil)

local throwing = assert(load("\nerror('boom')", "=loaded"))
print(pcall(throwing))
