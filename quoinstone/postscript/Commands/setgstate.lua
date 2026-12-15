-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setgstate/index.html sha256=c38b36d88842b359bf7c9b4c38c5ea7a645d23a3c6b126347685aae8a9dbe4b8
{!PSCommand#apply:"setgstate"}
{!PSStack:"gstate ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local obj = s[n]
  if vm.composite_kind(obj) ~= "gstate" then return nil, "typecheck" end
  vm.graphics.install_snapshot(obj.data[1])
  s[n] = nil
  return true
end
return {name = "setgstate", apply = apply}
