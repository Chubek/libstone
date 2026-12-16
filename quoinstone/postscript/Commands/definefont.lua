-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/definefont/index.html sha256=8cac85d0710f5478c420a8695c252dad0a182ba154281a10979204289ff657fc
{!PSCommand#apply:"definefont"}
{!PSStack:"key font -> font"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local key, err = vm.dictionary_key(s[n - 1])
  if err then return nil, err end
  if type(key) ~= "string" then return nil, "typecheck" end
  local ok
  ok, err = vm.font_resources.define(key, s[n])
  if not ok then return nil, err end
  s[n - 1], s[n] = s[n], nil
  return true
end
return {name = "definefont", apply = apply}
