-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentcmykcolor/index.html sha256=09782c17e47ce656ec081b9d6a745599dee88cf720f96f446679bcd7291a58bf
{!PSCommand#apply:"currentcmykcolor"}
{!PSStack:"-> cyan magenta yellow black"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n + 4 > vm.limit then return nil, "stackoverflow" end
  local c, m, y, k = vm.graphics.cmyk_color()
  if c == nil then return nil, m end
  s[n + 1], s[n + 2], s[n + 3], s[n + 4] = c, m, y, k
  return true
end
return {name = "currentcmykcolor", apply = apply}
