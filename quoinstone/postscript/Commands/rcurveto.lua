-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/rcurveto/index.html sha256=cb4e41bb55ef988ee6d0cbfe9ccb7bd5afb03f4762d538e10a531f3ccc019adb
{!PSCommand#apply:"rcurveto"}
{!PSStack:"dx1 dy1 dx2 dy2 dx3 dy3 ->"}
local function apply(vm)
  return vm.graphics.path_command("rcurveto")
end
return {name = "rcurveto", apply = apply}
