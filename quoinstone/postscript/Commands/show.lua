-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/show/index.html sha256=0fbdb341170cc352ef68b0dcc61a311f0f4df48e935c5ef211adc541d74b552f
{!PSCommand#apply:"show"}
{!PSStack:"string ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local ok, err = vm.font_resources.text(s[n], {})
  if not ok then return nil, err end
  s[n] = nil
  return true
end
return {name = "show", apply = apply}
