local fns = {}
for i = 1, 3 do fns[i] = function() return i end end
print(fns[1](), fns[2](), fns[3]())
local whiles = {}
local n = 1
while n <= 3 do
  local k = n
  whiles[k] = function() return k end
  n = n + 1
end
print(whiles[1](), whiles[2](), whiles[3]())

local generic = {}
for i, v in ipairs({10, 20, 30}) do
  generic[i] = function() return v end
end
print(generic[1](), generic[2](), generic[3]())

local repeats = {}
n = 0
repeat
  n = n + 1
  local k = n
  repeats[n] = function() return k end
until k == 3
print(repeats[1](), repeats[2](), repeats[3]())

local function report_exit()
  local before_break
  while true do
    local k = 17
    before_break = function() return k end
    break
  end
  local reused = 18
  local before_goto
  do
    local k = 19
    before_goto = function() return k end
    goto out
  end
  ::out::
  local also_reused = 20
  print(before_break(), before_goto(), reused, also_reused)
end
report_exit()

local function first_false(_, key)
  if key == nil then return false, 42 end
end
for key, value in first_false do print(key, value) end

local last_label
do
  local k = 21
  last_label = function() return k end
  goto done
  local skipped = 0
  ::done::
end
do
  goto done
  local skipped = 0
  ::done::
end
local reused = 22
print(last_label(), reused)

_ENV[true] = "chunk environment"
local function environment()
  return _ENV[true]
end
local function with_local_environment()
  local _ENV = { label = "local environment" }
  function read_label() return label end
  local function change_label(text) label = text end
  label = "same function environment"
  local before = read_label()
  change_label("changed")
  return before, read_label()
end
print(environment(), with_local_environment())
