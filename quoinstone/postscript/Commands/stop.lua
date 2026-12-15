-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/stop/index.html sha256=7aefc4af37b746b275c07f3642d1df3c6b1fc7e4b96e0859ce105e7431026fac
{!PSCommand#apply:"stop"}
{!PSStack:" ->"}
local function apply(vm)
  local ok, err = vm.unwind("stopped")
  if not ok then
    vm.quit_requested = true
    return true
  end
  if #vm.stack >= vm.limit then return nil, "stackoverflow" end
  vm.stack[#vm.stack+1] = true
  return true
end
return {name = "stop", apply = apply}
