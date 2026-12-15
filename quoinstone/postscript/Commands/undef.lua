-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/undef/index.html sha256=69a763eb80fd11e284659f535332c0f6b8ec45c6adb817bf7ad6750fd7f6476f
{!PSCommand#apply:"undef"}
{!PSStack:"dict key ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local d = s[n - 1]
  if vm.composite_kind(d) ~= "dict" then return nil, "typecheck" end
  if not d.writable then return nil, "invalidaccess" end
  local key, err = vm.dictionary_key(vm.scalar_value(s[n]))
  if err then return nil, err end
  local index = vm.dictionary_index(d, key)
  if index then table.remove(d.data, index) end
  d.length = #d.data
  s[n], s[n - 1] = nil, nil
  return true
end
return {name = "undef", apply = apply}
