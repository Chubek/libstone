-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/arc/index.html sha256=d511a19d4dd9c40a4ee8864b17fdcda477673afe127056454c99c262fea19c33
{!PSCommand#apply:"arc"}
{!PSStack:"x y r angle1 angle2 ->"}
local function apply(vm)
  return vm.graphics.arc("arc")
end
return {name = "arc", apply = apply}
