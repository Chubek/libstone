-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/nulldevice/index.html sha256=8383c31d3b1f36d9e0eb216836b695216d1b7e9183f98c81fb9d3656707af183
{!PSCommand#apply:"nulldevice"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.use_null_device()
end
return {name = "nulldevice", apply = apply}
