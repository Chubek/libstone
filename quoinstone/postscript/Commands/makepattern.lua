-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/makepattern/index.html sha256=eabe7f0bf7b7740669d960e59277963cce0b14b8154b1102615e20876b63a9a9
{!PSCommand#apply:"makepattern"}
{!PSStack:"dict matrix -> pattern"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local pattern, err = vm.graphics.make_pattern(s[n - 1], s[n])
  if not pattern then return nil, err end
  s[n - 1], s[n] = pattern, nil
  return true
end
return {name = "makepattern", apply = apply}
