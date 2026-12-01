-- A text chunk can run with a caller-provided environment.
local evaluate = assert(load("return price * quantity", "=invoice", "t", {
    price = 7,
    quantity = 6,
}))
assert(evaluate() == 42)

-- Use a closure without captured locals for an independently loadable chunk.
local bytes = string.dump(function(a, b) return a * b end)
local multiply = assert(load(bytes, "=multiply", "b"))
assert(multiply(6, 7) == 42)
return #bytes
