-- Exact Lua 5.4 runtime error text. Reference Lua prefixes the position and,
-- where it can, the offending variable ("attempt to perform arithmetic on a nil
-- value (local 'x')"); CCAMR's messages omit both, and one case reaches the
-- documented refusal for formatting a heap object. Differential gate: SKIP with
-- a reason (see SKIP.txt), never a silent pass.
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
