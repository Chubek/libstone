-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/identmatrix/index.html sha256=b10d1e95ccedb7b1ded38f2c94f4c47a18e99b911670984156d2829b27054e3e
{!PSCommand#apply:"identmatrix"}
{!PSStack:"matrix -> matrix"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local m = s[n]
  if vm.composite_kind(m) ~= "array" then return nil, "typecheck" end
  if not m.writable then return nil, "invalidaccess" end
  if m.length ~= 6 then return nil, "rangecheck" end
  local d, o = m.data, m.offset
  d[o + 1], d[o + 2], d[o + 3] = 1.0, 0.0, 0.0
  d[o + 4], d[o + 5], d[o + 6] = 1.0, 0.0, 0.0
  return true
end
return {name = "identmatrix", apply = apply}
