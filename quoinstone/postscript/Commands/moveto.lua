-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/moveto/index.html sha256=62f536e7a487168cb31500acb694194aee6ae67c2320cf098d337fbfc39364a2
{!PSCommand#apply:"moveto"}
{!PSStack:"x y ->"}
local function apply(vm)
  return vm.graphics.path_command("moveto")
end
return {name = "moveto", apply = apply}
