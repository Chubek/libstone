-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/rcheck/index.html sha256=daf7311ca8f991c278ab265d0f755b6b2ef2578e1fc9b0bc881df3448b2f9898
{!PSCommand#apply:"rcheck"}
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
  s[n] = not not o.readable
  return true
end
return {name = "rcheck", apply = apply}
