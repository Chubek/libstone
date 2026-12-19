local name = lshiba30pp.argument:match("^([A-Za-z_][A-Za-z_0-9]*)$")
assert(name, "expected #pragma sh_feature NAME")
if not lshiba30pp.defined(name) then
    lshiba30pp.define_object(name, "1")
end
