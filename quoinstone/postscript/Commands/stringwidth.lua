-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/stringwidth/index.html sha256=9c5e45edde15a49e37bb86e6ac6164c42abd5b54ab50eff10d62b5c61ca0b43c
{!PSCommand#apply:"stringwidth"}
{!PSStack:"string -> wx wy"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  if vm.composite_kind(s[n]) ~= "string" then return nil, "typecheck" end
  if not s[n].readable then return nil, "invalidaccess" end
  if n >= vm.limit then return nil, "stackoverflow" end
  local ok, x, y = vm.font_resources.text(s[n], {measure = true})
  if not ok then return nil, x end
  s[n], s[n + 1] = x, y
  return true
end
return {name = "stringwidth", apply = apply}
