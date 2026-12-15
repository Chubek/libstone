-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/srand/index.html sha256=3f11e2dbee2efbbe18a48ff4cbb1f647160f0701a1a121d6026b67ae1ea9a68c
{!PSCommand#apply:"srand"}
{!PSStack:"int ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  if type(s[n]) ~= "number" or math.type(s[n]) ~= "integer" then return nil, "typecheck" end
  vm.ps_random_state = s[n] % 2147483648
  s[n] = nil
  return true
end
return {name = "srand", apply = apply}
