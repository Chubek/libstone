-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/cos/index.html sha256=0f0422568857add73aaeefabe1b921a6ba2fa1656eacee4d1e0fdab9d281c756
{!PSCommand#apply:"cos"}
{!PSStack:"angle -> real"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  s[n] = math.cos(math.rad(x % 360))
  return true
end
return {name = "cos", apply = apply}
