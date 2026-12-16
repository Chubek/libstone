-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/awidthshow/index.html sha256=45330b2ba3cbd756fb311994469a791f89ae7769528854a32dd3974427dd5afe
{!PSCommand#apply:"awidthshow"}
{!PSStack:"cx cy char ax ay string ->"}
local function apply(vm)
  return vm.font_resources.spaced_text("awidthshow")
end
return {name = "awidthshow", apply = apply}
