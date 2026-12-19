-- Reference: PostScript Language Reference, third edition, composefont (pp. 545–546), §5.11.5; guide page absent.
{!PSCommand#apply:"composefont"}
{!PSStack:"key name array -> font"}
{!PSStack:"key string array -> font"}
{!PSStack:"key dict array -> font"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 3 then return nil, "stackunderflow" end
  local font, err = vm.composite_fonts.compose(s[n - 2], s[n - 1], s[n])
  if not font then return nil, err end
  s[n - 2], s[n - 1], s[n] = font, nil, nil
  return true
end
return {name = "composefont", apply = apply}
