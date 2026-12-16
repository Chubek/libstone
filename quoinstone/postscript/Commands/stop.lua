-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/stop/index.html sha256=7aefc4af37b746b275c07f3642d1df3c6b1fc7e4b96e0859ce105e7431026fac
{!PSCommand#apply:"stop"}
{!PSStack:" ->"}
local function apply(vm)
  return vm.stop()
end
return {name = "stop", apply = apply}
