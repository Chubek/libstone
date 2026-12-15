-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/lineto/index.html sha256=a2ceed02d7fff6133757e36175102f8490c23bea63878548a745c2e7fcd650cf
{!PSCommand#apply:"lineto"}
{!PSStack:"x y ->"}
local function apply(vm)
  return vm.graphics.path_command("lineto")
end
return {name = "lineto", apply = apply}
