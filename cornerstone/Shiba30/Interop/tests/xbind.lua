-- Validate the actual generated spec against Tourchstone's stock-Lua XBind
-- contract, independently of the C++ manifest and any native library load.
package.path = arg[1] .. "/?.lua;" .. package.path
local xbind = require("lxbind")
local m = dofile(arg[2])
xbind.validate_library(m)
assert(m.name=="scalar_fixture")
assert(#m.targets==3 and #m.functions==3)
assert(m.functions[1].name=="fixture_add")
assert(m.functions[1].returns=="int32_t")
assert(m.functions[1].params[1].c=="int32_t")
print("Generated XBind spec validated")
