local s = "This literal is longer than Lua's short-string threshold."
local function nested()
  return "This literal is longer than Lua's short-string threshold."
end
local function id(value) return string.format("%p", value) end
print(id(s) == id(nested()))
local loaded = assert(load("return " .. string.format("%q", s)))
print(s == loaded(), id(s) == id(loaded()), id(loaded()) == id(loaded()))
