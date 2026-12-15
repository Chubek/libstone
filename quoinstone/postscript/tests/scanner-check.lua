local function token(src, kind, text, nextpos)
  local t, p, err = scan(src, 1)
  assert(t and not err and t.kind == kind and t.text == text)
  assert(p == nextpos and t.finish == p)
end
token(" % comment\r\n/abc{", "literal_name", "/abc", 17)
token("//a", "immediate_name", "//a", 4)
token("/", "literal_name", "/", 2)
token("false%comment", "word", "false", 6)
token("(a(b\\)c)\\\r\nz)", "string", "(a(b\\)c)\\\r\nz)", 14)
token("<00 ff>", "hex", "<00 ff>", 8)
token("<~abc~>", "ascii85", "<~abc~>", 8)
token("<<", "dict_begin", "<<", 3)
token(">>", "dict_end", ">>", 3)
token("{", "delimiter", "{", 2)
local t, p = scan(" \0%tail", 1)
assert(t == nil and p == 8)
for _, s in ipairs({"(", "(abc\\", "<abcd", "<~abc", ">", ")"}) do
  local a, b, e = scan(s, 1)
  assert(a == nil and b == 1 and e == "syntaxerror")
end
local src = "{/n(hi)[1 2]} x"
local expected = {"{", "/n", "(hi)", "[", "1", "2", "]", "}", "x"}
local i = 1
for _, word in ipairs(expected) do
  local item
  item, i = scan(src, i)
  assert(item and item.text == word)
end
assert(scan(src, i) == nil)
return true
