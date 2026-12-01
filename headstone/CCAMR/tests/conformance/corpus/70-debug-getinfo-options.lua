-- debug.getinfo's `what` option string: the accepted letters, the exact field
-- set each one adds (alone and combined), the transfer counters, and the order
-- in which the reference validates the arguments.
local function keys(t)
  if t == nil then return 'nil' end
  local out = {}
  for k in pairs(t) do out[#out + 1] = k end
  table.sort(out)
  return table.concat(out, ',')
end
local function f() return 1 end

for _, option in ipairs({'', 'S', 'l', 'u', 'f', 't', 'n', 'L', 'r',
                         'Sl', 'uf', 'nS', 'St', 'Lr', 'SS', 'nfnf', 'lSufn'}) do
  print(string.format('[%s]', option), keys(debug.getinfo(f, option)),
        '|', keys(debug.getinfo(1, option)))
end
print('default', keys(debug.getinfo(1)))

-- The accepted letter set, probed one letter at a time.
local accepted = {}
for letter in ('abcdefghijklmnopqrstuvwxyzS L'):gsub(' ', ''):gmatch('.') do
  if pcall(debug.getinfo, 1, letter) then accepted[#accepted + 1] = letter end
end
table.sort(accepted)
print('accepted letters', table.concat(accepted, ''))

-- An invalid letter is only reported once the subject resolved: an out-of-range
-- level answers nil first.
print('past level bad option', tostring(debug.getinfo(99, 'Q')))
local ok, err = pcall(debug.getinfo, 1, 'Sq')
print('invalid option', ok, err)

-- The template must be a string; numbers are coerced, as `luaL_checklstring`
-- does, and then rejected as an option.
print('table option', pcall(debug.getinfo, 1, {}))
print('boolean option', pcall(debug.getinfo, 1, true))
print('number option', pcall(debug.getinfo, 1, 7))
print('nil option is the default', keys(debug.getinfo(1, nil)) == keys(debug.getinfo(1)))

-- An empty template is a table with no members, never nil.
local empty = debug.getinfo(1, '')
print('empty template', type(empty), keys(empty))

-- The transfer counters exist but stay zero: the reference only sets them while
-- a hook runs, and this runtime does not run hooks.
local transfers = debug.getinfo(1, 'r')
print('transfers', transfers.ftransfer, transfers.ntransfer)
local fn_transfers = debug.getinfo(f, 'r')
print('function transfers', fn_transfers.ftransfer, fn_transfers.ntransfer)

-- `activelines` is a table for a Lua function and absent for a C function.
print('activelines type', type(debug.getinfo(f, 'L').activelines),
      tostring(debug.getinfo(print, 'L').activelines))
