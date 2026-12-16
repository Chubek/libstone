-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/cshow/index.html sha256=ecc50f51cbf412178068ca3b3764996ee61904a4ab3df3b231d8be50881d2f22
{!PSCommand#apply:"cshow"}
{!PSStack:"proc string ->"}
local function apply(vm)
  return vm.font_resources.callback_text("each")
end
return {name = "cshow", apply = apply}
