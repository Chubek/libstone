-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/cvs/index.html sha256=5b099b6d7dd159d802996c7f941c9513ef2e87f85ce6b1be345b8693b26686e0
{!PSCommand#apply:"cvs"}
{!PSStack:"any string -> substring"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local value, dest = s[n - 1], s[n]
  if vm.scalar_value then value, dest = vm.scalar_value(value), vm.scalar_value(dest) end
  if vm.composite_kind(dest) ~= "string" then return nil, "typecheck" end
  if not dest.writable then return nil, "invalidaccess" end
  local text
  if vm.composite_kind(value) == "string" then
    if not value.readable then return nil, "invalidaccess" end
    text = vm.composite_bytes(value)
  elseif vm.name_is(value) or type(value) == "string" then
    text = vm.name_text(value)
  elseif vm.operator_is(value) or vm.operator_is_literal(value) then
    text = value.name
  elseif type(value) == "number" or type(value) == "boolean" then
    text = tostring(value)
  else text = "--nostringval--" end
  if #text > dest.length then return nil, "rangecheck" end
  for i = 1, #text do dest.data[dest.offset + i] = string.byte(text, i) end
  s[n - 1], s[n] = vm.composite_view(dest, 0, #text), nil
  return true
end
return {name = "cvs", apply = apply}
