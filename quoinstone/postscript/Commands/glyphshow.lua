-- Reference: PostScript Language Reference, third edition, glyphshow (p. 602), §§5.3 and 5.7; guide page absent.
{!PSCommand#apply:"glyphshow"}
{!PSStack:"name ->"}
{!PSStack:"cid ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local ok, err = vm.font_resources.show_glyph(s[n])
  if not ok then return nil, err end
  s[n] = nil
  return true
end
return {name = "glyphshow", apply = apply}
