-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/matrix/index.html sha256=34ddffc19dbcd78a8272bd02d7a05bca38470a6888438c661fedbdf8f655014d
{!PSCommand#apply:"matrix"}
{!PSStack:"-> matrix"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  local m = vm.composite_new("array", 6)
  m.data[1], m.data[2], m.data[3] = 1.0, 0.0, 0.0
  m.data[4], m.data[5], m.data[6] = 1.0, 0.0, 0.0
  s[n + 1] = m
  return true
end
return {name = "matrix", apply = apply}
