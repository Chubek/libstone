-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/xcheck/index.html sha256=6c56191d6d5c3edc571d6ff9f330ae90af64ad275b2fb2ada12fd37e53ba3d06
{!PSCommand#apply:"xcheck"}
{!PSStack:"any -> bool"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local value = s[n]
  local executable = false
  if vm.name_is(value) then
    executable = value.executable == true
  elseif vm.operator_is(value) then
    executable = true
  elseif vm.composite_kind(value) then
    executable = value.executable == true
  else
    executable = vm.scalar_executable(value)
  end
  s[n] = executable
  return true
end
return {name = "xcheck", apply = apply}
