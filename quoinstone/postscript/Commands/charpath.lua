-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/charpath/index.html sha256=c0f56da7879b081eb7611ccbdd31a4597c392a3ae3e38181df2834bd852a096c
{!PSCommand#apply:"charpath"}
{!PSStack:"string bool ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local outline = vm.scalar_value(s[n])
  if type(outline) ~= "boolean" then return nil, "typecheck" end
  local ok, err = vm.font_resources.text(s[n - 1], {capture = outline})
  if not ok then return nil, err end
  s[n - 1], s[n] = nil, nil
  return true
end
return {name = "charpath", apply = apply}
