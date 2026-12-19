-- Reference: PostScript Language Reference, third edition, rootfont (p. 651), §5.1.2; guide page absent.
{!PSCommand#apply:"rootfont"}
{!PSStack:"-> font"}
{!PSStack:"-> cidfont"}
local function apply(vm)
  local state = vm.graphics.current
  if not state.root_font then return vm.commands.currentfont.apply(vm) end
  local s, n = vm.stack, #vm.stack
  if n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = state.root_font
  return true
end
return {name = "rootfont", apply = apply}
