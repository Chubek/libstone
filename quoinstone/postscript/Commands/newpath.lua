-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/newpath/index.html sha256=90105c8ae749673cd289c713e0ab195efdb2d1017565dcf5daa66b4e679d07a2
{!PSCommand#apply:"newpath"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.path_command("newpath")
end
return {name = "newpath", apply = apply}
