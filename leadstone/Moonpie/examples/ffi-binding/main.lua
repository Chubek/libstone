local Point = ffi.load("Point")

local p = Point.new(3.0, 4.0)
print("Distance:", p:distance())  -- 5.0
