-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/atan/index.html sha256=cabb3b0e797bcf7503b3dd28ba7d053602eb626142e4522945de986a874f9273
{!PSCommand#apply:"atan"}
{!PSStack:"num den -> angle"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local y, x = s[n - 1], s[n]
  if vm.scalar_value then y, x = vm.scalar_value(y), vm.scalar_value(x) end
  if type(y) ~= "number" or type(x) ~= "number" then return nil, "typecheck" end
  if y == 0 and x == 0 then return nil, "undefinedresult" end
  local angle = math.deg(math.atan(y, x))
  if angle < 0 then angle = angle + 360.0 end
  s[n - 1], s[n] = angle, nil
  return true
end
return {name = "atan", apply = apply}
