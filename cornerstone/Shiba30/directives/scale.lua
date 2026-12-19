-- #sh_scale NAME FACTOR snapshots a numeric factor after macro expansion.
local name, expr = lshiba30pp.argument:match("^([A-Za-z_][A-Za-z_0-9]*)%s+(.+)$")
assert(name, "expected #sh_scale NAME FACTOR")
local factor = lshiba30pp.expand(expr)
assert(factor:match("^[1-9][0-9]*$"), "expected positive decimal scale")
assert(not lshiba30pp.defined(name), "macro already defined: " .. name)
lshiba30pp.define_function(name, "x", "((x) * " .. factor .. ")")
