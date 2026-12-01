-- Use --lib-path examples/lua/libs or set CCAMR_PATH to that directory.
local units = meta.load_library("inventory.units")
assert(units.total(3, 14) == 42)
return units.total(3, 14)
