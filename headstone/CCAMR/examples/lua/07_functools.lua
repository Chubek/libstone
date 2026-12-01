local f = functools
local source = table.pack(1, nil, 3, 4)
local normalized = f.map(function(value) return value or 0 end, source)
local selected = f.filter(function(value) return value >= 3 end, normalized)
local total = f.lfold(function(acc, value) return acc + value end, selected, 0)
assert(normalized.n == 4 and selected.n == 2 and total == 7)

local add = function(a, b) return a + b end
local add_five = f.partial(add, 5)
local multiply = f.curry(function(a, b) return a * b end, 2)
assert(add_five(6) == 11 and multiply(6)(7) == 42)

local first, second = f.apply(function(a, b) return b, a end, {6, 7})
assert(first == 7 and second == 6)
local squares = f.pmap(function(value) return value * value end, {1, 2, 3}, 2)
assert(squares.n == 3 and squares[1] == 1 and squares[3] == 9)
return total, table.concat(squares, ", ")
