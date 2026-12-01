-- coroutine.isyieldable([co]): no argument asks about the caller; any present
-- argument must be a thread, nil included. A thread argument reports that
-- thread's own state -- false for the main thread, true for a fresh, suspended
-- or dead coroutine -- and a native (C) callback boundary is not yieldable.
local main = coroutine.running()
local fresh = coroutine.create(function() coroutine.yield('yielded') end)
print('main noarg', coroutine.isyieldable())
print('main self', coroutine.isyieldable(main))
print('fresh', coroutine.isyieldable(fresh), coroutine.status(fresh))
print('resume', coroutine.resume(fresh))
print('suspended', coroutine.isyieldable(fresh), coroutine.status(fresh))
print('resume', coroutine.resume(fresh))
print('dead', coroutine.isyieldable(fresh), coroutine.status(fresh))
-- Surplus arguments are ignored by the reference implementation.
print('surplus', coroutine.isyieldable(fresh, 'ignored'))
local co = coroutine.create(function()
  print('inside', coroutine.isyieldable())
  print('inside self', coroutine.isyieldable(coroutine.running()))
  print('inside main', coroutine.isyieldable(main))
  local seen
  table.sort({2, 1}, function(a, b)
    seen = coroutine.isyieldable()
    return a < b
  end)
  print('inside native callback', seen)
  print('inside after callback', coroutine.isyieldable())
end)
print('resume', coroutine.resume(co))
print('main after', coroutine.isyieldable())

-- An explicit non-thread argument is an error. Lua names the function from the
-- calling instruction for a direct call, and from the loaded chunk for a value
-- passed to pcall; only the direct form carries the `chunk:line:` prefix.
local ok, err = pcall(function() return coroutine.isyieldable(nil) end)
print('direct nil', ok, err)
local ok2, err2 = pcall(coroutine.isyieldable, nil)
print('pcall nil', ok2, err2)
local ok3, err3 = pcall(function() return coroutine.isyieldable('x') end)
print('direct string', ok3, err3)
local ok4, err4 = pcall(coroutine.isyieldable, {})
print('pcall table', ok4, err4)
local ok5, err5 = pcall(coroutine.isyieldable, 2.5)
print('pcall number', ok5, err5)
