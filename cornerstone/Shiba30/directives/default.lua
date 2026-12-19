local name, replacement = lshiba30pp.argument:match("^([A-Za-z_][A-Za-z_0-9]*)%s+(.+)$")
assert(name, "expected #sh_default NAME replacement")
if not lshiba30pp.defined(name) then
    lshiba30pp.define_object(name, replacement)
end
