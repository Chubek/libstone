-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/rmoveto/index.html sha256=78dfad02873d4df7d7aa001705d52d160d3a4307a4488d317e12dddb03cf2c6b
{!PSCommand#apply:"rmoveto"}
{!PSStack:"dx dy ->"}
local function apply(vm)
  return vm.graphics.path_command("rmoveto")
end
return {name = "rmoveto", apply = apply}
