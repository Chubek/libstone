-- Lexical upvalues: a borrowed slot becomes a shared box only when a closure
-- reachable from the return value survives the slot's owning activation.
local M = {}
local tag = {}
local activation_key = {}

function M.is(value)
  return type(value) == "table" and value.tag == tag
end

local function scalar(value)
  local kind = type(value)
  return kind == "string" or kind == "number" or kind == "boolean"
end

local function capturable(value)
  return scalar(value) or M.is(value)
end

function M.open(env, captures)
  local frame = {env = env, locals = {}, refs = {}, captures = captures or {}}
  env[activation_key] = frame
  return frame
end

function M.bind(frame, name, value)
  frame.locals[name] = true
  frame.env[name] = value
end

function M.active(env)
  return assert(env[activation_key], "closure operation outside a lexical activation")
end

local function read(ref)
  if ref.box then return ref.box.value end
  assert(ref.owner.env, "closure capture has expired")
  return ref.owner.env[ref.name]
end

local function get(frame, name)
  if frame.locals[name] then return frame.env[name] end
  return read(assert(frame.captures[name], "unknown lexical binding " .. name))
end

local function borrow(frame, name)
  if not frame.locals[name] then
    return assert(frame.captures[name], "unknown lexical binding " .. name)
  end
  local ref = frame.refs[name]
  if not ref then
    ref = {owner = frame, name = name}
    frame.refs[name] = ref
  end
  return ref
end

function M.close(frame, ok, result)
  if ok and M.is(result) then
    local pending, seen = {result}, {}
    -- Iterate, since returned closures can capture sibling or nested closures.
    while #pending > 0 do
      local item = table.remove(pending)
      if not seen[item] then
        seen[item] = true
        for _, ref in pairs(item.captures) do
          local value = read(ref)
          if ref.owner == frame then
            ref.box = {value = value}
            ref.owner = nil
          end
          if M.is(value) and not seen[value] then pending[#pending + 1] = value end
        end
      end
    end
  end
  frame.env[activation_key] = nil
  frame.env = nil
end

local function assign(frame, name, value)
  local old = get(frame, name)
  -- An escaping closure may leave via return, not through a captured store.
  assert(scalar(old) and type(value) == type(old), "Closure:Set requires a scalar of the binding's type")
  if frame.locals[name] then
    frame.env[name] = value
  else
    local ref = frame.captures[name]
    if ref.box then ref.box.value = value else ref.owner.env[ref.name] = value end
  end
end

local function identifier(value)
  assert(type(value) == "string" and value:match("^[%a_][%w_]*$")
         and value ~= "__tilly_frames",
         "expected a lexical binding name")
  return value
end

local function trim(value)
  return (value:gsub("^%s+", ""):gsub("%s+$", ""))
end

local function names(value, seen)
  local list = {}
  value = trim(value or "")
  if value == "" then return list end
  for word in (value .. ","):gmatch("(.-),") do
    local name = identifier(trim(word))
    assert(not seen[name], "duplicate closure binding " .. name)
    seen[name] = true
    list[#list + 1] = name
  end
  return list
end

local function values(form, minimum, maximum)
  assert(form.raw == "" and #form.kids >= minimum and #form.kids <= maximum,
         "invalid closure expression body for " .. form.head)
  for _, child in ipairs(form.kids) do
    assert(child.evaluate, "expected expression in " .. form.head)
  end
end

local function invoke(closure, args, depth)
  assert(M.is(closure), "Closure:Call requires a Closure")
  assert(#args == #closure.params, "closure argument count mismatch")
  assert(depth <= 128, "closure nesting limit exceeded")
  local env = {__tilly_frames = {}}
  local frame = M.open(env, closure.captures)
  frame.depth = depth
  for i, name in ipairs(closure.params) do M.bind(frame, name, args[i]) end
  local ok, result = pcall(function()
    local value
    for _, step in ipairs(closure.body) do value = step.evaluate(env) end
    return value
  end)
  M.close(frame, ok, result)
  for _, handle in pairs(env.__tilly_frames) do modules["std.system.env"].release(handle) end
  if not ok then error(result) end
  return result
end

M.forms = {Make = true, Call = true, Get = true, Set = true}
M.options = {
  Make = {captures = "string", params = "string"},
  Call = {name = "string"},
  Set = {name = "string"},
}
M.children = true

function M.lower(form)
  if form.op == "Make" then
    values(form, 1, 128)
    local seen = {}
    local captures = names(form.a.captures, seen)
    local params = names(form.a.params, seen)
    form.capture_names, form.param_names = captures, params
    return function(env)
      local frame = M.active(env)
      local refs = {}
      for _, name in ipairs(captures) do
        assert(capturable(get(frame, name)), "cannot capture non-scalar binding " .. name)
        refs[name] = borrow(frame, name)
      end
      return {tag = tag, captures = refs, params = params, body = form.kids}
    end
  elseif form.op == "Get" then
    assert(#form.kids == 0, "Closure:Get takes a binding name")
    local name = identifier(trim(form.raw))
    form.binding = name
    return function(env) return get(M.active(env), name) end
  elseif form.op == "Set" then
    values(form, 1, 1)
    local name = identifier(form.a.name)
    form.binding = name
    return function(env)
      local value = form.kids[1].evaluate(env)
      assign(M.active(env), name, value)
    end
  else
    values(form, 0, 128)
    local name = identifier(form.a.name)
    form.binding = name
    return function(env)
      local frame = M.active(env)
      local closure = get(frame, name)
      assert(M.is(closure), "Closure:Call requires a Closure")
      assert(#form.kids == #closure.params, "closure argument count mismatch")
      local args = {}
      for _, child in ipairs(form.kids) do
        local value = child.evaluate(env)
        assert(capturable(value), "closure arguments must be scalars or Closures")
        args[#args + 1] = value
      end
      return invoke(closure, args, (frame.depth or 0) + 1)
    end
  end
end

function M.check(form, visible)
  if form.module == M then
    if form.op == "Make" then
      local inner = {}
      for _, name in ipairs(form.capture_names) do
        assert(visible[name], "unknown closure capture " .. name)
        inner[name] = true
      end
      for _, name in ipairs(form.param_names) do inner[name] = true end
      visible = inner
    else
      assert(visible[form.binding], "unknown lexical binding " .. form.binding)
    end
  end
  for _, child in ipairs(form.kids) do M.check(child, visible) end
end

return M
