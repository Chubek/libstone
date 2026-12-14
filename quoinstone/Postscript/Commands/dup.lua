-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/dup/index.html sha256=babdfcac6e0f3e7490a153c704c1f42e5239225f4071169eb481d12dff0dc9c9
{!PSCommand#apply:"dup"}
{!PSStack:"obj -> obj obj"}
local function apply(vm)
  local s = vm.stack
  if #s == 0 then return nil, "stackunderflow" end
  if vm.limit and #s >= vm.limit then return nil, "stackoverflow" end
  s[#s + 1] = s[#s]
  return true
end
return {name = "dup", apply = apply}
