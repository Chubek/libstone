-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/showpage/index.html sha256=93ddd9fedc77a7e7c4d4d8bca84fc6c1e3bef4bb5441b3f58888a01f3babe8a6
{!PSCommand#apply:"showpage"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.output_page("showpage")
end
return {name = "showpage", apply = apply}
