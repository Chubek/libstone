-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/eq/index.html sha256=89c44284a1381c599308ea51f9979b2ca259ff162a4b2b0bbb2e210cf61769ef
{!PSCommand#apply:"eq"}
{!PSStack:"any1 any2 -> bool"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local a, b = s[n - 1], s[n]
  if vm.scalar_value then a, b = vm.scalar_value(a), vm.scalar_value(b) end
  if vm.operator_base then a, b = vm.operator_base(a), vm.operator_base(b) end
  local ak, bk = vm.composite_kind(a), vm.composite_kind(b)
  local result
  if vm.name_is and (vm.name_is(a) or vm.name_is(b)) then
    local an, bn = vm.name_text(a), vm.name_text(b)
    if an and bn then result = an == bn
    elseif an and bk == "string" then
      if not b.readable then return nil, "invalidaccess" end
      result = an == vm.composite_bytes(b)
    elseif bn and ak == "string" then
      if not a.readable then return nil, "invalidaccess" end
      result = bn == vm.composite_bytes(a)
    else result = false end
  elseif (ak == "string" or type(a) == "string") and
     (bk == "string" or type(b) == "string") then
    if (ak == "string" and not a.readable) or
       (bk == "string" and not b.readable) then return nil, "invalidaccess" end
    local alen, blen
    if ak == "string" then alen = a.length else alen = #a end
    if bk == "string" then blen = b.length else blen = #b end
    result = alen == blen
    if result then
      for i = 1, alen do
        local av, bv
        if ak == "string" then av = a.data[a.offset + i] else av = string.byte(a, i) end
        if bk == "string" then bv = b.data[b.offset + i] else bv = string.byte(b, i) end
        if av ~= bv then result = false; break end
      end
    end
  elseif ak or bk then
    result = false
    if ak and ak == bk then
      if ak == "dict" then result = a.data == b.data
      else result = a.data == b.data and a.offset == b.offset and a.length == b.length end
    end
  else result = a == b end
  s[n - 1], s[n] = result, nil
  return true
end
return {name = "eq", apply = apply}
