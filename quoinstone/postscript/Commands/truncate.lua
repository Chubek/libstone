-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/truncate/index.html sha256=83e0c251aa0f4cf76d0d54e30e4f02b8b59fa58f7e62e243dff52676045e322b
{!PSCommand#apply:"truncate"}
{!PSStack:"int -> int"}
{!PSStack:"real -> real"}
local function apply(vm)
  local s = vm.stack
  local n = #s
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  if math.type(x) == "float" then
    if x < 0 then x = math.ceil(x) + 0.0
    else x = math.floor(x) + 0.0 end
  end
  s[n] = x
  return true
end
return {name = "truncate", apply = apply}
