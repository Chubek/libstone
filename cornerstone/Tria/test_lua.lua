local tria = require("tria")
local grammar = assert(tria.compile("pair <- word ':' word; word <- [a-z]+; byte <- .;"))
local tree = assert(grammar:parse("abc:xyz"))
assert(#tree == 3 and tree[1].name == "pair" and tree[1].next == 4)
assert(tree[2].name == "word" and tree[2].text == "abc")
assert(tree[3].begin == 4 and tree[3]["end"] == 7 and tree[3].text == "xyz")
assert(assert(tria.parse(grammar, "\255", "byte"))[1].text == "\255")

local failed, err = grammar:parse("abc:")
assert(failed == nil and err.offset == 4 and err.line == 1 and err.column == 5)
assert(err.message:find("expected", 1, true))
failed, err = grammar:parse("abc:\0")
assert(failed == nil and err.offset == 4 and err.message:find("NUL", 1, true))
failed, err = tria.compile("pair <- missing;")
assert(failed == nil and err.message:find("missing", 1, true))

grammar = nil
collectgarbage()
assert(tree[3].text == "xyz")
