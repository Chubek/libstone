-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/initmatrix/index.html sha256=33a25741b829a358eaf73b4bb2c9037a5eaacde468c99f703674956e99af7ea3
{!PSCommand#apply:"initmatrix"}
{!PSStack:"->"}
local function apply(vm)
  local state = vm.graphics.current
  local src = state.default_matrix or state.device.default_matrix
  state.ctm = {src[1], src[2], src[3], src[4], src[5], src[6]}
  return true
end
return {name = "initmatrix", apply = apply}
