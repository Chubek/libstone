-- #sh_port NAME NUMBER emits a declaration for the port ATX rule.
local name, expr = lshiba30pp.argument:match("^([A-Za-z_][A-Za-z_0-9]*)%s+(.+)$")
assert(name, "expected #sh_port NAME NUMBER")
local number = lshiba30pp.expand(expr)
assert(number:match("^[1-9][0-9]*$"), "expected positive decimal port number")
lshiba30pp.write("port " .. name .. " : " .. number .. ";\n")
