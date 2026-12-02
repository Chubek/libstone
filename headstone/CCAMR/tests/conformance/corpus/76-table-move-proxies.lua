local values = {10, 20, 30}
local log = {}
local mt = {
  __index = function(_, k)
    log[#log + 1] = "r" .. k
    return values[k]
  end,
  __newindex = function(_, k, v)
    log[#log + 1] = "w" .. k
    values[k] = v
  end,
  __eq = function() return true end,
}
local a, b = setmetatable({}, mt), setmetatable({}, mt)
print(rawequal(table.move(a, 1, 3, 2, b), b))
print(table.concat(log, ","), table.concat(values, ","))
local abort = {}
local source = setmetatable({}, {__index = function(_, k)
  print(k)
  error(abort)
end})
local ok, err = pcall(table.move, source, 1, math.maxinteger, 0)
print(ok, rawequal(err, abort))
