-- Exact Lua 5.4 runtime error text, including the chunk, line, and operand or
-- callable name when Lua can recover one.
local cases = {
  function() local x = nil; return x + 1 end,
  function() local f = {}; return f() end,
  function() local t = nil; return t.field end,
  function() return 1 // 0 end,
  function() return math.floor("x") end,
  function() return setmetatable(1, {}) end,
}
for i, f in ipairs(cases) do
  local ok, err = pcall(f)
  print(i, tostring(ok), type(err), tostring(err))
end
