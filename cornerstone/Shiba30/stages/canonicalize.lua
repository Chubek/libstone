-- Canonicalize spellings that the C23 parser retains verbatim in these roles.
local aliases = {
    specifier = {
        _Bool = "bool",
        _Thread_local = "thread_local",
        _Alignas = "alignas",
        __const = "const",
        __restrict = "restrict",
        __restrict__ = "restrict",
        __volatile__ = "volatile",
        __inline = "inline",
        __inline__ = "inline",
    },
    qualifier = {
        __const = "const",
        __restrict = "restrict",
        __restrict__ = "restrict",
        __volatile__ = "volatile",
    },
    unary = { _Alignof = "alignof" },
}

for id = 0, lshiba30.count() - 1 do
    local node = lshiba30.node(id)
    local spellings = aliases[node.kind]
    if spellings then
        local preferred = spellings[node.text]
        if preferred then
            lshiba30.rewrite(id, node.kind, preferred)
        end
    end
end
