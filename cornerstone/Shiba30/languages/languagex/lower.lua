local number, name, value = nil, nil, nil
for i = 0, lshiba30.count() - 1 do
  local n = lshiba30.node(i)
  if n.kind == "number" then number = i; value = n.text end
  if n.kind == "name" then name = i end
end
-- number is a grammar-checked decimal lexeme; the native MLVM verifier
-- independently checks signed i64 literal range and SSA operands.
lshiba30.write('{"operations":[{"name":"language_x.constant","results":["%v"],"operands":[],"literals":["' ..
  value .. '"],"node":' .. number .. '},{"name":"language_x.assign","results":[],"operands":["%v"],"node":' .. name .. '}]}')
