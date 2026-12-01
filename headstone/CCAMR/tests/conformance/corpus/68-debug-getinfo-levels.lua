-- debug.getinfo level form: level 0 is the running C function (debug.getinfo
-- itself), the frames follow innermost first, a native call boundary owns one
-- level, and levels past the outermost frame answer nil. Also covers the
-- argument protocol and its exact error text.
local function keys(t)
  if t == nil then return 'nil' end
  local out = {}
  for k in pairs(t) do out[#out + 1] = k end
  table.sort(out)
  return table.concat(out, ',')
end

-- Level 0: the C function that is running.
local zero = debug.getinfo(0, 'Sflnurt')
print('level0', zero.what, zero.source, zero.short_src, zero.linedefined,
      zero.lastlinedefined, zero.currentline, zero.name, zero.namewhat,
      zero.nparams, zero.isvararg, zero.nups, zero.istailcall,
      zero.ftransfer, zero.ntransfer, zero.func == debug.getinfo,
      tostring(zero.activelines))

-- Level 1 is this chunk: a main chunk with no prototype line of its own.
local one = debug.getinfo(1, 'Slnu')
print('level1', one.what, one.short_src, one.linedefined, one.lastlinedefined,
      one.nparams, one.isvararg, one.nups, '[' .. one.namewhat .. ']',
      tostring(one.name))

-- Names come from the calling instruction.
local function local_fn() return debug.getinfo(1, 'n') end
local via_local = local_fn()
print('local name', via_local.name, via_local.namewhat)
function corpus_global_fn() return debug.getinfo(1, 'n') end
local via_global = corpus_global_fn()
print('global name', via_global.name, via_global.namewhat)
local holder = {m = function() return debug.getinfo(1, 'n') end}
local via_method = holder:m()
print('method name', via_method.name, via_method.namewhat)
local via_field = holder.m()
print('field name', via_field.name, via_field.namewhat)

-- A Lua frame entered from a native function has that C function above it.
local boundary, above
pcall(function()
  boundary = debug.getinfo(2, 'Slnu')
  above = debug.getinfo(3, 'S')
end)
print('boundary', boundary.what, boundary.source, boundary.short_src,
      boundary.linedefined, boundary.lastlinedefined, boundary.currentline,
      boundary.name, boundary.namewhat, boundary.nparams, boundary.isvararg,
      boundary.nups, tostring(boundary.activelines))
print('above boundary', above.what, above.linedefined)

-- Nested Lua calls keep their own currentline.
local function inner_line()
  local self_info = debug.getinfo(1, 'l')
  local caller_info = debug.getinfo(2, 'l')
  return self_info.currentline, caller_info.currentline
end
local function outer_line()
  local self_line, caller_line = inner_line()
  return self_line, caller_line
end
local inner_line_no, outer_line_no = outer_line()
print('currentlines', inner_line_no, outer_line_no)

-- Levels outside the retained stack, and the argument protocol.
print('past stack', tostring(debug.getinfo(50, 'S')))
print('negative', tostring(debug.getinfo(-1, 'S')))
print('negative bad option', tostring(debug.getinfo(-1, 'Q')))
local ok, err = pcall(debug.getinfo, 'x')
print('bad subject', ok, err)
local ok2, err2 = pcall(debug.getinfo)
print('no subject', ok2, err2)
local ok3, err3 = pcall(function() return debug.getinfo(nil) end)
print('nil subject', ok3, err3)
local ok4, err4 = pcall(debug.getinfo, 1.5)
print('float subject', ok4, err4)
local ok5, err5 = pcall(debug.getinfo, 1, 'Q')
print('bad option', ok5, err5)
local ok6, err6 = pcall(debug.getinfo, 1, {})
print('table option', ok6, err6)
local ok7, err7 = pcall(function() return debug.getinfo(1, 'Sx') end)
print('direct bad option', ok7, err7)
print('numeric subject string', keys(debug.getinfo('1', 'S')))
print('float integral subject', keys(debug.getinfo(1.0, 'S')))
