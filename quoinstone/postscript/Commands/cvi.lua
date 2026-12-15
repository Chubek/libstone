-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/cvi/index.html sha256=61df882710c6422770ee585589d2d2adea2a290ff934587df0f5306e6f1d5ae4
{!PSCommand#apply:"cvi"}
{!PSStack:"int -> int"}
{!PSStack:"real -> int"}
{!PSStack:"string -> int"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local operand = s[n]
  if vm.scalar_value then operand = vm.scalar_value(operand) end
  local value, err = vm.numeric_operand(operand)
  if err then return nil, err end
  if math.type(value) ~= "integer" then
    if value ~= value or value == math.huge or value == -math.huge then
      return nil, "rangecheck"
    end
    if value < 0 then value = math.ceil(value) else value = math.floor(value) end
    value = math.tointeger(value)
    if not value then return nil, "rangecheck" end
  end
  s[n] = value
  return true
end
return {name = "cvi", apply = apply}
