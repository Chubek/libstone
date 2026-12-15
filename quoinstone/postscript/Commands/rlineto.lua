-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/rlineto/index.html sha256=0dbf6895ea0e38561f0ee390637a175d9afea0679093359f28c6199e30d7e523
{!PSCommand#apply:"rlineto"}
{!PSStack:"dx dy ->"}
local function apply(vm)
  return vm.graphics.path_command("rlineto")
end
return {name = "rlineto", apply = apply}
