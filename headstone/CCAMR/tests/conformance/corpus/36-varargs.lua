local function count(...) return select("#", ...) end
local function join(...) return table.concat({...}, ",") end
local function first(...) return (select(1, ...)) end
local function tail(...) return select(2, ...) end
print(count(), count(nil), count(1, nil, 3))
print(join(1, 2, 3), join())
print(first("a", "b"), tail("a", "b", "c"))
local function sum(...)
  local s = 0
  for i = 1, select("#", ...) do s = s + select(i, ...) end
  return s
end
print(sum(1, 2, 3, 4))
local function packn(...) return table.pack(...).n end
print(packn(nil, nil, nil))
local function forward(...) return ... end
print(forward(7, 8, 9))
print(select("#", forward(1, 2)))
