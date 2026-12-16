-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setpagedevice/index.html sha256=acf50bce6ea3e429ec8a9249293ad5297b5bfba3355a831ec2cfadca69afd0fd
{!PSCommand#apply:"setpagedevice"}
{!PSStack:"dict ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local ok, err = vm.graphics.configure_page_device(s[n])
  if not ok then return nil, err end
  s[n] = nil
  return true
end
return {name = "setpagedevice", apply = apply}
