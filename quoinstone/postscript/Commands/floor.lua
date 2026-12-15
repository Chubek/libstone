-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/floor/index.html sha256=e29fa3d72b2175ffae84ac5d770ec97341c02326d91865cdce074a6595dc9063
{!PSCommand#apply:"floor"}
{!PSStack:"int -> int"}
{!PSStack:"real -> real"}
local function apply(vm)
  local s = vm.stack
  local n = #s
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if type(x) ~= "number" then return nil, "typecheck" end
  if math.type(x) == "float" then s[n] = math.floor(x) + 0.0 end
  return true
end
return {name = "floor", apply = apply}
