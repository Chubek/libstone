-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentgstate/index.html sha256=5ab056c5f6b6b87e4f0c660d4e217141edb58f3ddf76c70942b8aac1528a7b08
{!PSCommand#apply:"currentgstate"}
{!PSStack:"gstate -> gstate"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local obj = s[n]
  if vm.composite_kind(obj) ~= "gstate" then return nil, "typecheck" end
  local state, err = vm.graphics.snapshot(obj.global)
  if not state then return nil, err end
  obj.data[1] = state
  return true
end
return {name = "currentgstate", apply = apply}
