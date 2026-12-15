-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/add/index.html sha256=f6b9ae94884097533d4f007f37765820f76ae1c85774070a3134aa92b4cd6662
{!PSCommand#apply:"add"}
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
    if (b > 0 and a > math.maxinteger - b) or
       (b < 0 and a < math.mininteger - b) then r = (a + 0.0) + b
    else r = a + b end
  else r = a + b end
  if r ~= r or r == math.huge or r == -math.huge then return nil, "undefinedresult" end
  s[n - 1], s[n] = r, nil
  return true
end
return {name = "add", apply = apply}
