-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/wcheck/index.html sha256=580cda79c17634c971135bba75ea4daaf4f58c7daf1b8e4cc3c632b7d85eda61
{!PSCommand#apply:"wcheck"}
{!PSStack:"array -> bool"}
{!PSStack:"packedarray -> bool"}
{!PSStack:"dict -> bool"}
{!PSStack:"string -> bool"}
{!PSStack:"file -> bool"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local o = s[n]
  local kind = vm.composite_kind(o)
  if kind ~= "array" and kind ~= "packedarray" and kind ~= "dict" and
     kind ~= "string" and kind ~= "file" then return nil, "typecheck" end
  s[n] = not not o.writable
  return true
end
return {name = "wcheck", apply = apply}
