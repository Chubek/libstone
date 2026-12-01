collectgarbage("stop")
local a, b = {}, {}
keep = {a, b}
local first = {__gc = function() print("obsolete") end}
setmetatable(b, first)
setmetatable(a, {__gc = function(self)
    print("last registered", self == a)
    assert(collectgarbage() == nil)
    first.__gc = setmetatable({}, {__call = function(_, other)
        print("first registered", other == b)
    end})
    setmetatable({}, {__gc = function() print("registered too late") end})
    keep = self
    error("continue shutdown")
end})
local guard <close> = setmetatable({}, {__close = function() print("close") end})
print("body")
