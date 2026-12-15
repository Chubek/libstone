-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/mul/index.html sha256=b7ef400333e01445359a5756343f2d07920eafc44504a8f3a6d0a15bedc8abf0
{!PSCommand#apply:"mul"}
{!PSStack:"int int -> int_or_real"}
{!PSStack:"int real -> real"}
{!PSStack:"real int -> real"}
{!PSStack:"real real -> real"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local a, b = s[n - 1], s[n]
  if vm.scalar_value then a, b = vm.scalar_value(a), vm.scalar_value(b) end
  if type(a) ~= "number" or type(b) ~= "number" then return nil, "typecheck" end
  local r
  if math.type(a) == "integer" and math.type(b) == "integer" then
    r = a * b
    if (a == math.mininteger and b == -1) or
       (b ~= 0 and r // b ~= a) then r = (a + 0.0) * b end
  else r = a * b end
  if r ~= r or r == math.huge or r == -math.huge then return nil, "undefinedresult" end
  s[n - 1], s[n] = r, nil
  return true
end
return {name = "mul", apply = apply}
