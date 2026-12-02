local function guard(close)
  return setmetatable({}, {__close = close})
end

local original, replacement = {}, {}
for _, with_handler in ipairs{false, true} do
  local handled = {}
  local function handler(err)
    handled[#handled + 1] = err
    return {cause = err}, "discarded"
  end
  local function check(err, expected)
    assert((with_handler and err.cause or err) == expected)
  end
  local function body()
    local outer <close> = guard(function(_, err)
      check(err, replacement)
      assert(coroutine.yield("outer") == "third")
    end)
    local inner <close> = guard(function(_, err)
      check(err, original)
      local nested <close> = guard(function(_, nested_error)
        check(nested_error, replacement)
        assert(coroutine.yield("nested") == "second")
      end)
      assert(coroutine.yield("inner") == "first")
      error(replacement)
    end)
    error(original)
  end
  local co = coroutine.create(function()
    if with_handler then return xpcall(body, handler) end
    return pcall(body)
  end)
  local function at_another_depth(...) return table.pack(coroutine.resume(co, ...)) end
  local ok, event = coroutine.resume(co)
  assert(ok and event == "inner")
  collectgarbage()
  local result = at_another_depth("first")
  assert(result[1] and result[2] == "nested")
  ok, event = coroutine.resume(co, "second")
  assert(ok and event == "outer")
  collectgarbage()
  result = at_another_depth("third")
  assert(result.n == 3 and result[1] and not result[2])
  check(result[3], replacement)
  assert(#handled == (with_handler and 2 or 0))
end

local seen
local co
co = coroutine.create(function()
  local x <close> = guard(function(_, err)
    assert(coroutine.running() == co)
    seen = err
    error(replacement)
  end)
  error(original)
end)
local ok, err = coroutine.resume(co)
assert(not ok and err == original and seen == nil)
ok, err = coroutine.close(co)
assert(not ok and err == replacement and seen == original)
assert(coroutine.close(co))

local wrapped = coroutine.wrap(function()
  local x <close> = guard(function(_, err)
    assert(err == original)
    error(replacement)
  end)
  error(original)
end)
ok, err = pcall(wrapped)
assert(not ok and err == replacement)

local abandoned = coroutine.create(function()
  pcall(function()
    local outer <close> = guard(function(_, pending)
      assert(pending == nil)
      seen = "closed"
    end)
    local inner <close> = guard(function(_, pending)
      assert(pending == original)
      coroutine.yield("suspended")
      error("closer should not resume after explicit close")
    end)
    error(original)
  end)
end)
ok, err = coroutine.resume(abandoned)
assert(ok and err == "suspended")
assert(coroutine.close(abandoned) and seen == "closed")
print("protected unwinding OK")
