-- A coroutine owns its own stack. `debug.getinfo` levels and `error`'s level
-- argument both stop at the coroutine's base frame; the resumer's frames belong
-- to another Lua thread and are not part of it.
local function render_level(tag)
  for level = 0, 4 do
    local info = debug.getinfo(level, 'S')
    print(tag, level, info and info.what or 'nil', info and info.linedefined or '-')
  end
end

local co = coroutine.create(function()
  render_level('co')
  print('co body', debug.getinfo(1, 'S').what, tostring(debug.getinfo(2, 'S')),
        tostring(debug.getinfo(3, 'S')))
end)
print('resume', coroutine.resume(co))

-- `error`'s level walk ends at the same base: a level past the coroutine's own
-- frames adds no `chunk:line:` prefix, while level 1 still does.
local function report(tag, err)
  local chunk, line, rest = err:match('^(.-):(%d+): (.*)$')
  if chunk then
    print(tag, 'prefixed', rest)
  else
    print(tag, 'bare', err)
  end
end
local co1 = coroutine.create(function() error('level one', 1) end)
local co2 = coroutine.create(function() error('level two', 2) end)
local co3 = coroutine.create(function() error('level three', 3) end)
local _, e1 = coroutine.resume(co1)
local _, e2 = coroutine.resume(co2)
local _, e3 = coroutine.resume(co3)
report('co error 1', e1)
report('co error 2', e2)
report('co error 3', e3)

-- On the main thread the same levels do reach the chunk and its host boundary.
local _, m2 = pcall(function() error('main two', 2) end)
local _, m3 = pcall(function() error('main three', 3) end)
local _, m4 = pcall(function() error('main four', 4) end)
report('main error 2', m2)
report('main error 3', m3)
report('main error 4', m4)
