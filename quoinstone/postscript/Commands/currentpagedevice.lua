-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentpagedevice/index.html sha256=89b8745e53ac02b903708f7d63af88205820efbebaf3fa99c9857baa6075948e
{!PSCommand#apply:"currentpagedevice"}
{!PSStack:"-> dict"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n >= vm.limit then return nil, "stackoverflow" end
  local dict, err = vm.graphics.page_device_dictionary()
  if not dict then return nil, err end
  s[n + 1] = dict
  return true
end
return {name = "currentpagedevice", apply = apply}
