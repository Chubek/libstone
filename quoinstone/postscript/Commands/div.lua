-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/div/index.html sha256=dfb6abb4da35a7df6193dc68dab670a73660f246d5f74440276ddb3faf0709e6
{!PSCommand#apply:"div"}
{!PSStack:"num num -> real"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local a, b = s[n - 1], s[n]
  if vm.scalar_value then a, b = vm.scalar_value(a), vm.scalar_value(b) end
  if type(a) ~= "number" or type(b) ~= "number" then return nil, "typecheck" end
  if b == 0 then return nil, "undefinedresult" end
  local r = a / b
  if r ~= r or r == math.huge or r == -math.huge then return nil, "undefinedresult" end
  s[n - 1], s[n] = r, nil
  return true
end
return {name = "div", apply = apply}
