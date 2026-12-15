-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/le/index.html sha256=43f1df083a76d4ca6127468655ac5b2bf36e5f67abd391e7e1d6e2dd8b271bbb
{!PSCommand#apply:"le"}
{!PSStack:"num1 num2 -> bool"}
{!PSStack:"string1 string2 -> bool"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local a, b = s[n - 1], s[n]
  if vm.scalar_value then a, b = vm.scalar_value(a), vm.scalar_value(b) end
  local result
  if type(a) == "number" and type(b) == "number" then result = a <= b
  elseif vm.composite_kind(a) == "string" and vm.composite_kind(b) == "string" then
    if not a.readable or not b.readable then return nil, "invalidaccess" end
    local order = 0
    for i = 1, math.min(a.length, b.length) do
      local av, bv = a.data[a.offset + i], b.data[b.offset + i]
      if av < bv then order = -1; break end
      if av > bv then order = 1; break end
    end
    if order == 0 then
      if a.length < b.length then order = -1
      elseif a.length > b.length then order = 1 end
    end
    result = order <= 0
  else return nil, "typecheck" end
  s[n - 1], s[n] = result, nil
  return true
end
return {name = "le", apply = apply}
