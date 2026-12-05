-- Inspect private upvalue descriptors in CCAMR without exposing a Tilly
-- directive for allocation state.
local function make(env, captures)
  local body = {{evaluate = function() return 0 end}}
  return M.lower({op="Make", head="Make", a={captures=captures}, raw="", kids=body})(env)
end

local function call(env, name)
  return M.lower({op="Call", head="Call", a={name=name}, raw="", kids={}})(env)
end

local outer = {}
local frame = M.open(outer)
M.bind(frame, "x", 1)
local a, b = make(outer, "x"), make(outer, "x")
local ref = a.captures.x
assert(ref == b.captures.x and ref.owner == frame and ref.box == nil)
M.bind(frame, "a", a)
assert(call(outer, "a") == 0 and ref.box == nil, "local call must not box")
M.close(frame, true, 0)
assert(ref.box == nil and frame.env == nil, "normal scalar return must not box")

local outer2 = {}
local frame2 = M.open(outer2)
M.bind(frame2, "x", 1)
M.bind(frame2, "dead", 0)
local first, second = make(outer2, "x"), make(outer2, "x")
local unused = make(outer2, "dead")
M.bind(frame2, "first", first)
M.bind(frame2, "second", second)
local wrapper = make(outer2, "first,second")
local x = first.captures.x
assert(x.box == nil)
outer2.x = 2

-- Returning an inherited reference across a shorter scope must not close it.
local child = {}
local child_frame = M.open(child, {x=x})
local forwarded = make(child, "x")
M.close(child_frame, true, forwarded)
assert(x.owner == frame2 and x.box == nil)

M.close(frame2, true, wrapper)
assert(x.owner == nil and x.box.value == 2 and second.captures.x.box == x.box)
assert(wrapper.captures.first.box.value == first and wrapper.captures.second.box.value == second)
assert(unused.captures.dead.box == nil and frame2.env == nil)

local failed = {}
local activation = M.open(failed)
M.bind(activation, "n", 4)
local lost = make(failed, "n")
M.close(activation, false, lost)
assert(lost.captures.n.box == nil and activation.env == nil, "unwinding must not box")
