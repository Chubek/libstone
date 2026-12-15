-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/sub/index.html sha256=2b87b5ca0a493e2db552f8a16906257721966357580c0f574040f886027749d0
{!PSCommand#apply:"sub"}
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
    if (b < 0 and a > math.maxinteger + b) or
       (b > 0 and a < math.mininteger + b) then r = (a + 0.0) - b
    else r = a - b end
  else r = a - b end
  if r ~= r or r == math.huge or r == -math.huge then return nil, "undefinedresult" end
  s[n - 1], s[n] = r, nil
  return true
end
return {name = "sub", apply = apply}
