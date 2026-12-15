-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/sqrt/index.html sha256=6ef087b5aa860825ff4ef94474fa500165e4e02babfda075416b78272029304c
{!PSCommand#apply:"sqrt"}
{!PSStack:"num -> real"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  if type(s[n]) ~= "number" then return nil, "typecheck" end
  if s[n] < 0 then return nil, "rangecheck" end
  s[n] = math.sqrt(s[n])
  return true
end
return {name = "sqrt", apply = apply}
