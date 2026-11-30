local Base = {}
Base.__index = Base
function Base.new(x) local o = setmetatable({}, Base); o.x = x; return o end
function Base:get() return self.x end
function Base:describe() return "Base:" .. self:get() end
local Derived = setmetatable({}, {__index = Base})
Derived.__index = Derived
function Derived.new(x) local o = Base.new(x); return setmetatable(o, Derived) end
function Derived:get() return self.x * 2 end
local b = Base.new(5)
local d = Derived.new(5)
print(b:describe(), d:describe(), b:get(), d:get())
print(getmetatable(d) == Derived, getmetatable(Derived).__index == Base)
local obj = setmetatable({}, {__index = {inherited = "yes"}})
print(obj.inherited, obj.missing)
