-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/or/index.html sha256=c438d65475c6e4d7ac8927fd84fad9707342b2a1706837ca8942995e140d5927
{!PSCommand#apply:"or"}
{!PSStack:"bool1 bool2 -> bool3"}
{!PSStack:"int1 int2 -> int3"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local a, b = s[n - 1], s[n]
  if vm.scalar_value then a, b = vm.scalar_value(a), vm.scalar_value(b) end
  local result
  if type(a) == "boolean" and type(b) == "boolean" then
    result = a or b
  elseif math.type(a) == "integer" and math.type(b) == "integer" then
    result = a | b
  else return nil, "typecheck" end
  s[n - 1], s[n] = result, nil
  return true
end
return {name = "or", apply = apply}
