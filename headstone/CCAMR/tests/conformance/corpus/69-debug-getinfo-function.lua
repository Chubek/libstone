-- debug.getinfo function form: a Lua closure reports its prototype (chunk name,
-- definition lines, `what`, parameter and upvalue counts) with no current line
-- or call-site name, while a C function reports the reference's fixed fields
-- and no activelines. Also covers chunk-name rendering and the `func` field.
local function render(t)
  if t == nil then return 'nil' end
  local out = {}
  for k in pairs(t) do out[#out + 1] = k end
  table.sort(out)
  local parts = {}
  for _, k in ipairs(out) do
    local v = t[k]
    if type(v) == 'function' then
      v = '<function>'
    elseif type(v) == 'table' then
      local lines = {}
      for line in pairs(v) do lines[#lines + 1] = line end
      table.sort(lines)
      v = '{' .. table.concat(lines, ',') .. '}'
    end
    parts[#parts + 1] = k .. '=' .. tostring(v)
  end
  return table.concat(parts, ' ')
end

-- The body falls through, so its implicit return is attributed to the closing
-- `end` in both implementations and `activelines` agrees exactly.
local chunk = 'local a = 1\n'
           .. 'local function inner(x, y)\n'
           .. '  a = x + y\n'
           .. 'end\n'
           .. 'return inner'
local inner = load(chunk, '=shape')()
print('lua fn', render(debug.getinfo(inner, 'flnStu')))
print('lua fn L', render(debug.getinfo(inner, 'L')))
print('lua fn func identity', debug.getinfo(inner, 'f').func == inner)

-- The same closure through a file-style chunk name.
local file_chunk = load('local up = 1\nreturn function()\n  return up\nend', '@module/thing.lua')()
local file_info = debug.getinfo(file_chunk, 'Snu')
print('file fn', file_info.what, file_info.source, file_info.short_src,
      file_info.linedefined, file_info.lastlinedefined, file_info.nparams,
      file_info.isvararg, file_info.nups)

-- A chunk whose linedefined is 0 is a main chunk, like the interpreter's own.
local chunk_fn = load('return 1', '=loaded_main')
print('main fn', render(debug.getinfo(chunk_fn, 'S')))

-- Vararg and method functions.
local vararg_fn = debug.getinfo(function(a, ...) return a end, 'u')
print('vararg fn', vararg_fn.nparams, vararg_fn.isvararg, vararg_fn.nups)
local object = {}
function object:method(x, y) return x + y end
print('method fn', render(debug.getinfo(object.method, 'Su')))

-- Upvalue counts include `_ENV` when the body reads a global.
local up1, up2 = 1, 2
local function captured() return up1 + up2 + math.pi end
print('nups with env', debug.getinfo(captured, 'u').nups)
local function pure(a, b) return a + b end
print('nups pure', debug.getinfo(pure, 'u').nups, debug.getinfo(pure, 'S').what)

-- C functions: the reference reports no prototype lines, no activelines and
-- vararg with zero parameters.
print('C fn', render(debug.getinfo(print, 'Slnuftr')))
print('C fn activelines', render(debug.getinfo(print, 'L')))
print('C fn identity', debug.getinfo(print, 'f').func == print)
print('C fn u only', render(debug.getinfo(print, 'u')))
print('C library fn', render(debug.getinfo(string.gsub, 'S')))

-- Level 0 is the running C function, and its `func` is the very function that
-- was called.
local zero = debug.getinfo(0, 'Sflnurt')
print('level0', render(zero))
print('level0 identity', zero.func == debug.getinfo)

-- `L` on a function reports activelines; `L` alone is that single member.
local lines_only = debug.getinfo(pure, 'L')
print('L only', render(lines_only))

-- The thread form describes a function subject from any thread: the prototype
-- does not depend on that thread's stack.
local dead = coroutine.create(function() end)
coroutine.resume(dead)
print('dead thread function', dead and coroutine.status(dead),
      render(debug.getinfo(dead, pure, 'Su')))
print('fresh thread C function', render(debug.getinfo(coroutine.create(function() end), print, 'S')))
