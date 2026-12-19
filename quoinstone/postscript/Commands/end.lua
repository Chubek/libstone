-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/end/index.html sha256=4216d5e1da2d837e2c4c2c87e44e1eeedd5646828f162ddd83867013ea346312
{!PSCommand#apply:"end"}
{!PSStack:" ->"}
local function apply(vm)
  local ds = vm.dictionaries
  if #ds <= vm.dict_base then return nil, "dictstackunderflow" end
  ds[#ds] = nil
  return true
end
return {name = "end", apply = apply}
