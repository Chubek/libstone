-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/length/index.html sha256=9df08ea5077a62e4255a715354ac5a2b55a8057ef60fa0ea71068e21033dc781
{!PSCommand#apply:"length"}
{!PSStack:"array -> int"}
{!PSStack:"packedarray -> int"}
{!PSStack:"string -> int"}
{!PSStack:"dict -> int"}
{!PSStack:"name -> int"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 1 then return nil, "stackunderflow" end
  local obj = s[top]
  if vm.name_is and vm.name_is(obj) then s[top] = #obj.text; return true end
  if type(obj) == "string" then s[top] = #obj; return true end
  local kind = vm.composite_kind(obj)
  if kind ~= "array" and kind ~= "packedarray" and kind ~= "string" and kind ~= "dict" then
    return nil, "typecheck"
  end
  if not obj.readable then return nil, "invalidaccess" end
  -- Dictionary views share entries, but their cached length is not shared.
  if kind == "dict" then s[top] = #obj.data else s[top] = obj.length end
  return true
end
return {name = "length", apply = apply}
