-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/pop/index.html sha256=d523f3c339f4fa11c6f887249b8cd68a3a0c2bc8a9bc6132e86be989a2dbd0d2
{!PSCommand#apply:"pop"}
{!PSStack:"obj -> --"}
local function apply(vm)
  local s = vm.stack
  local n = #s
  if n < 1 then return nil, "stackunderflow" end
  s[n] = nil
  return true
end
return {name = "pop", apply = apply}
