local types = {}
for i = 0, lshiba30.count() - 1 do
  local n = lshiba30.node(i)
  if n.kind == "number" then
    types[#types + 1] = '{"node":' .. i .. ',"spelling":"LanguageX.Integer"}'
  end
end
lshiba30.write('{"status":"checked","types":[' .. table.concat(types,",") .. ']}')
