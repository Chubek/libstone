-- Directive names resolve to global Lua functions during explicit expansion.
function InsertAnswer(ast, symbols, directive)
    assert(symbols.tag == "symtab" and directive.target == "answer")
    local body = ast.children[2]
    local fragment = ppx.parse(ppx.from_source("local answer: Int64 = 42"))
    local decl = fragment.children[2].children[1]
    local quoted = meta.rewrite.quote(decl)
    meta.rewrite.splice(body, 1, 0, meta.rewrite.unquote(quoted))
    return ast
end

meta.parse("{!InsertAnswer#answer}\nreturn answer")
assert(meta.expand_directives({strict = true}) == 1)
assert(#meta.directives() == 0)
local document = meta.serialize(meta.ast())
assert(document:find("Int64", 1, true))
assert(meta.run_sexpr(document) == 42)
return document
