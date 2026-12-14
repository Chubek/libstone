-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/exch/index.html sha256=7209f08693ea79da29b45880e887c708450cd8c8d454421ae466f8a2f49649cd
{!PSCommand#apply:"exch"}
{!PSStack:"obj1 obj2 -> obj2 obj1"}
local function apply(vm)
  local s = vm.stack
  local n = #s
  if n < 2 then return nil, "stackunderflow" end
  s[n-1], s[n] = s[n], s[n-1]
  return true
end
return {name = "exch", apply = apply}
