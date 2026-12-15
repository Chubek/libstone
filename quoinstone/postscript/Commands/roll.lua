-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/roll/index.html sha256=b37ff4e7e3facc8803ce6e1cd24513552d1bfb091ae711bac9f8c6772d62d9a3
{!PSCommand#apply:"roll"}
{!PSStack:"any1 ... anyn n j -> any1' ... anyn'"}
local function apply(vm)
  local s = vm.stack
  local depth = #s
  if depth < 2 then return nil, "stackunderflow" end
  local n, j = vm.scalar_value(s[depth - 1]), vm.scalar_value(s[depth])
  if math.type(n) ~= "integer" or math.type(j) ~= "integer" then return nil, "typecheck" end
  if n < 0 then return nil, "rangecheck" end
  if n > depth - 2 then return nil, "stackunderflow" end
  s[depth], s[depth - 1] = nil, nil
  if n == 0 then return true end
  j = j % n
  local first = depth - 1 - n
  local tmp = {}
  for i = 0, n - 1 do tmp[(i + j) % n + 1] = s[first + i] end
  for i = 0, n - 1 do s[first + i] = tmp[i + 1] end
  return true
end
return {name = "roll", apply = apply}
