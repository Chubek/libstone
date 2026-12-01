-- The development CLI grants read access to the script directory.
-- Run from headstone/CCAMR so this relative path names the bundled module.
local file <close> = assert(io.open("examples/lua/libs/inventory/units.lua", "r"))
local source = assert(file:read("*a"))
local module = assert(load(source, "=inventory.units", "t"))()
assert(module.lib.total(6, 7) == 42)
return #source
