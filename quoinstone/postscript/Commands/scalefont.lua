-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/scalefont/index.html sha256=2ff0b7a3235cb4e43169721bce8a38b029dcc10bb3b33d0d7e8d2947bda46766
{!PSCommand#apply:"scalefont"}
{!PSStack:"font scale -> font"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local font, err = vm.font_resources.scale(s[n - 1], s[n])
  if not font then return nil, err end
  s[n - 1], s[n] = font, nil
  return true
end
return {name = "scalefont", apply = apply}
