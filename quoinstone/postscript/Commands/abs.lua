-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/abs/index.html sha256=ca120e96da609b1a188594f6ac37c7dcec0168824804fc1a795abd328adfc0be
{!PSCommand#apply:"abs"}
{!PSStack:"int -> int_or_real"}
{!PSStack:"real -> real"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  if x ~= x or x == math.huge or x == -math.huge then return nil, "undefinedresult" end
  if math.type(x) == "integer" and x == math.mininteger then
    s[n] = -(x + 0.0)
  else
    s[n] = math.abs(x)
  end
  return true
end
return {name = "abs", apply = apply}
