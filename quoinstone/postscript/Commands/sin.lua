-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/sin/index.html sha256=08792d63f78c490137a993726f33803a3904ead10b3a87210181c3b2ca050814
{!PSCommand#apply:"sin"}
{!PSStack:"angle -> real"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  s[n] = math.sin(math.rad(x % 360))
  return true
end
return {name = "sin", apply = apply}
