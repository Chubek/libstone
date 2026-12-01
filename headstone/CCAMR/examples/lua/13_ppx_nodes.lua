local tree = ppx.parse(ppx.from_source("local n: Int64 = 40; return n + 1"))
assert(ppx.find(tree, "type-name").children[1] == "Int64")

local rewritten = ppx.transform(tree, function(node)
    if ppx.tag(node) == "integer" and ppx.children(node)[1] == "1" then
        return ppx.node("integer", "2")
    end
    return node
end)

local document = ppx.emit(rewritten)
assert(ppx.validate(document))
assert(meta.run_sexpr(document) == 42)
return document
