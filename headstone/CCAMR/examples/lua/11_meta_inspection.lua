local source = [[
{!Inspect#amount:(units)}
local amount: Int64 = 42
return amount
]]

local tokens = meta.lex("return 42")
assert(tokens[1].kind == "return" and tokens[2].text == "42")
local ast = meta.parse(source)
assert(ast.tag == "chunk" and meta.symbols().tag == "symtab")
local directives = meta.directives(nil, "amount")
assert(#directives == 1 and directives[1].params[1] == "units")

local json = meta.serialize(source, {format = "json", semantic = true, spans = true})
assert(json:find("Int64", 1, true) and json:find("@span", 1, true))
local document = meta.serialize(ast)
assert(meta.load_sexpr(document).tag == "chunk")
assert(meta.run_sexpr(document) == 42)
return json
