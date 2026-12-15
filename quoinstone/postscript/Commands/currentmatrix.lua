-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentmatrix/index.html sha256=9a3f6d07fc9d9f95804c3bc6c5104db7833a33d17f11971ffd8562ddec30dfd3
{!PSCommand#apply:"currentmatrix"}
{!PSStack:"matrix -> matrix"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local m = s[n]
  if vm.composite_kind(m) ~= "array" then return nil, "typecheck" end
  if not m.writable then return nil, "invalidaccess" end
  if m.length ~= 6 then return nil, "rangecheck" end
  for i = 1, 6 do m.data[m.offset + i] = vm.graphics.current.ctm[i] end
  return true
end
return {name = "currentmatrix", apply = apply}
