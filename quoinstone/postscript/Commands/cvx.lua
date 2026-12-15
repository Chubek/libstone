-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/cvx/index.html sha256=48e0001b283f4825beed544ea5571e2a7289d72fce7c0f050b05bcc725406a11
{!PSCommand#apply:"cvx"}
{!PSStack:"any -> any"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local value = s[n]
  if vm.name_is(value) then
    s[n] = vm.name_new(value.text, true)
  elseif type(value) == "string" then
    s[n] = vm.name_new(value, true)
  elseif vm.operator_is_literal(value) then
    s[n] = vm.operator_base(value)
  elseif vm.composite_kind(value) and not value.executable then
    local view = {}
    for k, v in pairs(value) do view[k] = v end
    view.executable = true
    s[n] = view
  else
    s[n] = vm.scalar_with_executable(value, true)
  end
  return true
end
return {name = "cvx", apply = apply}
