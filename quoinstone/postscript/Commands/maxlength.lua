-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/maxlength/index.html sha256=df8b68344a3461e820326de4864d89422a39abd338afc14c1638a7c52594b99b
{!PSCommand#apply:"maxlength"}
{!PSStack:"dict -> int"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local d = s[n]
  if vm.composite_kind(d) ~= "dict" then return nil, "typecheck" end
  if not d.readable then return nil, "invalidaccess" end
  s[n] = d.data.capacity
  return true
end
return {name = "maxlength", apply = apply}
