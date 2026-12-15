-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/load/index.html sha256=a2c941f8e1f7740d2cbe3f2e15cccdc1fc625adf4bc83334aefac86e99b6830f
{!PSCommand#apply:"load"}
{!PSStack:"key -> value"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local key, err = vm.dictionary_key(vm.scalar_value(s[n]))
  if err then return nil, err end
  local d, index
  d, index, err = vm.dictionary_find(key)
  if err then return nil, err end
  if not d then return nil, "undefined" end
  s[n] = d.data[index].value
  return true
end
return {name = "load", apply = apply}
