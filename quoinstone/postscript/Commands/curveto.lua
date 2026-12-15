-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/curveto/index.html sha256=02f10bfa21f58172486582140cd4f754772154f867df95bcabf9d6202de141ea
{!PSCommand#apply:"curveto"}
{!PSStack:"x1 y1 x2 y2 x3 y3 ->"}
local function apply(vm)
  return vm.graphics.path_command("curveto")
end
return {name = "curveto", apply = apply}
