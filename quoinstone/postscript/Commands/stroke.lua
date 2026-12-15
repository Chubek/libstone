-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/stroke/index.html sha256=a9ed3c4c11519ea738c744218e2c011a93a3d5a1e6df867b2cbf22842ea29999
{!PSCommand#apply:"stroke"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.paint("stroke")
end
return {name = "stroke", apply = apply}
