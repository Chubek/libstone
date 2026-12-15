-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/arcn/index.html sha256=e89cf88616aceebab3b3987334533075d9c25334318fdbfe573f1878b9958c0a
{!PSCommand#apply:"arcn"}
{!PSStack:"x y r angle1 angle2 ->"}
local function apply(vm)
  return vm.graphics.arc("arcn")
end
return {name = "arcn", apply = apply}
