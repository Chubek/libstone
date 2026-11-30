local function fact(n) if n <= 1 then return 1 end return n * fact(n - 1) end
print(fact(10))
local function fib(n) if n < 2 then return n end return fib(n - 1) + fib(n - 2) end
print(fib(15))
local function make()
  local count = 0
  local function inc() count = count + 1; return count end
  local function get() return count end
  return inc, get
end
local inc, get = make()
inc(); inc(); inc()
print(get())
local fns = {}
local function make_reader(n) return function() return n end end
for i = 1, 3 do fns[i] = make_reader(i) end
print(fns[1](), fns[2](), fns[3]())
local function outer()
  local x = 10
  local function mid()
    local function inner() x = x + 1; return x end
    return inner
  end
  return mid()
end
local g = outer()
print(g(), g())
