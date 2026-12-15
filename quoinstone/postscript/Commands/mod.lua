-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/mod/index.html sha256=81d78bf450558366cb73181ca9af86e93b596317232810c8db1daa3ef9eb0905
{!PSCommand#apply:"mod"}
{!PSStack:"int1 int2 -> remainder"}
local function apply(vm)
  local s = vm.stack
  local n = #s
  if n < 2 then return nil, "stackunderflow" end
  local a, b = s[n - 1], s[n]
  if vm.scalar_value then a, b = vm.scalar_value(a), vm.scalar_value(b) end
  if math.type(a) ~= "integer" or math.type(b) ~= "integer" then
    return nil, "typecheck"
  end
  if b == 0 then return nil, "undefinedresult" end
  local result = math.fmod(a, b)
  s[n - 1], s[n] = result, nil
  return true
end
return {name = "mod", apply = apply}
