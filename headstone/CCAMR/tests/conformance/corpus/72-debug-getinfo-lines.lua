-- debug.getinfo 'L': activelines holds one key per line of the function that
-- carries code, including the closing `end`, because Lua's parser always emits
-- a final return attributed to that line. Keys are printed in order so the set
-- is compared, not the table's iteration order.
local function keys(t)
  if t == nil then return 'nil' end
  local out = {}
  for k in pairs(t) do out[#out + 1] = k end
  table.sort(out)
  return table.concat(out, ',')
end

local function falls_off()
  local x = 1
end

local function returns_last()
  local y = 2
  return y
end

print('fall', keys(debug.getinfo(falls_off, 'L').activelines))
print('ret', keys(debug.getinfo(returns_last, 'L').activelines))
print('native', debug.getinfo(print, 'L').activelines)

-- 'L' composes with the other letters without changing them.
local both = debug.getinfo(returns_last, 'SL')
print('composed', both.what, keys(both.activelines))
