-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/cvr/index.html sha256=848825948922bf5cb50df3051c6c6f342e8ebae1324f58921906c25a4b0d52d1
{!PSCommand#apply:"cvr"}
{!PSStack:"int -> real"}
{!PSStack:"real -> real"}
{!PSStack:"string -> real"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local operand = s[n]
  if vm.scalar_value then operand = vm.scalar_value(operand) end
  local value, err = vm.numeric_operand(operand)
  if err then return nil, err end
  if value ~= value or value == math.huge or value == -math.huge then
    return nil, "undefinedresult"
  end
  if math.type(value) == "integer" then value = value + 0.0 end
  s[n] = value
  return true
end
return {name = "cvr", apply = apply}
