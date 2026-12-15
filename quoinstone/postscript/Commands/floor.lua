-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/floor/index.html sha256=e29fa3d72b2175ffae84ac5d770ec97341c02326d91865cdce074a6595dc9063
{!PSCommand#apply:"floor"}
{!PSStack:"int -> int"}
{!PSStack:"real -> real"}
local function apply(vm)
  local s = vm.stack
  local n = #s
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  if math.type(x) == "float" then x = math.floor(x) + 0.0 end
  s[n] = x
  return true
end
return {name = "floor", apply = apply}
