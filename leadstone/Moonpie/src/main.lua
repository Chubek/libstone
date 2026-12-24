-- Moonpie Lua example
local function fibonacci(n)
    if n <= 1 then
        return n
    end
    return fibonacci(n - 1) + fibonacci(n - 2)
end

print("Fibonacci(10) =", fibonacci(10))
