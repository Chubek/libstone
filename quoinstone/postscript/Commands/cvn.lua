-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/cvn/index.html sha256=b671d2147eabc64cf97e89f36c217605aaaa00004b050dcd441361a376c759f6
{!PSCommand#apply:"cvn"}
{!PSStack:"string -> name"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local o = s[n]
  if vm.composite_kind(o) ~= "string" then return nil, "typecheck" end
  if not o.readable then return nil, "invalidaccess" end
  if o.length > vm.max_name_length then return nil, "limitcheck" end
  s[n] = vm.name_new(vm.composite_bytes(o), o.executable == true)
  return true
end
return {name = "cvn", apply = apply}
