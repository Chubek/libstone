-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/ceiling/index.html sha256=a54cd08c9917eac710caf5da3ee03dc63fca2c1debbd0b66b338523a07797bbf
{!PSCommand#apply:"ceiling"}
{!PSStack:"int -> int"}
{!PSStack:"real -> real"}
local function apply(vm)
  local s = vm.stack
  local n = #s
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  if math.type(x) == "float" then x = math.ceil(x) + 0.0 end
  s[n] = x
  return true
end
return {name = "ceiling", apply = apply}
