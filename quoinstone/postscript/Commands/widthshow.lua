-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/widthshow/index.html sha256=5357b72d0f3e7830384e75111319703e158dcc97ee057c5968fd8eb68486260b
{!PSCommand#apply:"widthshow"}
{!PSStack:"cx cy char string ->"}
local function apply(vm)
  return vm.font_resources.spaced_text("widthshow")
end
return {name = "widthshow", apply = apply}
