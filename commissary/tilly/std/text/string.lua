-- Byte-oriented text operations. ASCII case conversion leaves UTF-8 bytes intact.
local function case(text, letters, delta)
  return (text:gsub(letters, function(c) return string.char(c:byte() + delta) end))
end

local function starts_with(text, needle)
  return text:sub(1, #needle) == needle
end

local function ends_with(text, needle)
  return needle == "" or text:sub(-#needle) == needle
end

local ops = {
  Trim = function(text) return (text:gsub("^[ \t\r\n\v\f]+", ""):gsub("[ \t\r\n\v\f]+$", "")) end,
  Upper = function(text) return case(text, "[a-z]", -32) end,
  Lower = function(text) return case(text, "[A-Z]", 32) end,
  ByteLength = function(text) return #text end,
  StartsWith = starts_with,
  EndsWith = ends_with,
  Contains = function(text, needle) return text:find(needle, 1, true) ~= nil end,
}

local forms, options = {}, {}
for name in pairs(ops) do
  forms[name] = true
  options[name] = {from = "string"}
end
for _, name in ipairs({"StartsWith", "EndsWith", "Contains"}) do
  options[name].needle = "string"
end

return {
  forms = forms, options = options, children = true,
  lower = function(f)
    local op = ops[f.op]
    local needle = f.a.needle
    assert(not options[f.op].needle or needle ~= nil, f.head .. " requires needle")
    local from, child, raw = f.a.from, f.kids[1], f.raw
    assert(#f.kids <= 1 and not (from and child), f.head .. " takes one input")
    assert(not (from or child) or raw == "", f.head .. " takes one input")
    assert(not child or child.evaluate, f.head .. " requires an expression child")
    assert(not from or from:match("^[%a_][%w_]*$"), f.head .. " from must name a binding")
    if not from and not child then
      local value = op(raw, needle)
      return function() return value end
    end
    return function(env)
      local value
      if child then value = child.evaluate(env) else value = env[from] end
      assert(type(value) == "string", f.head .. " requires a String input")
      return op(value, needle)
    end
  end,
}
