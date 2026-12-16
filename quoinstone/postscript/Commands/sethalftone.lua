-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/sethalftone/index.html sha256=472f2804bdbc9b66ec539ec0d20b91eb27d98d80d57f240c6cefc275b3c33453
{!PSCommand#apply:"sethalftone"}
{!PSStack:"halftone ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local ok, err = vm.graphics.set_halftone(s[n])
  if not ok then return nil, err end
  s[n] = nil
  return true
end
return {name = "sethalftone", apply = apply}
