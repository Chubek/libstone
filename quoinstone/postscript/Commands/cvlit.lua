-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/cvlit/index.html sha256=a5a2ab7cb2eec3b4d859e1e409c2d52597d5efc8d94a070f641196fb801fe024
{!PSCommand#apply:"cvlit"}
{!PSStack:"any -> any"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local value = s[n]
  if vm.name_is(value) then
    s[n] = vm.name_new(value.text, false)
  elseif vm.operator_is(value) then
    s[n] = vm.operator_literal(value)
  elseif vm.composite_kind(value) and value.executable then
    local view = {}
    for k, v in pairs(value) do view[k] = v end
    view.executable = false
    s[n] = view
  elseif vm.scalar_executable(value) then
    s[n] = vm.scalar_with_executable(value, false)
  end
  return true
end
return {name = "cvlit", apply = apply}
