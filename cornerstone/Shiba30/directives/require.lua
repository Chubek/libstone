-- #sh_require NAME checks the active preprocessor environment.
local name = lshiba30pp.argument:match("^([A-Za-z_][A-Za-z_0-9]*)$")
assert(name, "expected #sh_require NAME")
assert(lshiba30pp.defined(name), "missing required macro " .. name)
