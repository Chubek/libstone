-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/round/index.html sha256=f2d113ecbadc5c19390e3601167d81990f66ec7f3632465e33a30e79584aab2f
{!PSCommand#apply:"round"}
{!PSStack:"int -> int"}
{!PSStack:"real -> real"}
local function apply(vm)
  local s = vm.stack
  local n = #s
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  if math.type(x) == "float" then
    local lower = math.floor(x)
    if x - lower >= 0.5 then lower = lower + 1.0 end
    x = lower + 0.0
  end
  s[n] = x
  return true
end
return {name = "round", apply = apply}
