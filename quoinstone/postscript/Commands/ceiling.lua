-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/ceiling/index.html sha256=a54cd08c9917eac710caf5da3ee03dc63fca2c1debbd0b66b338523a07797bbf
{!PSCommand#apply:"ceiling"}
{!PSStack:"int -> int"}
{!PSStack:"real -> real"}
local function apply(vm)
  local s = vm.stack
  local n = #s
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if type(x) ~= "number" then return nil, "typecheck" end
  if math.type(x) == "float" then s[n] = math.ceil(x) + 0.0 end
  return true
end
return {name = "ceiling", apply = apply}
