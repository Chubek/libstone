-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/filter/index.html sha256=e6957cd3b562a333ac6e2fb3e8129b54140900a85275f7d4e9a16fabff9eb3b3
{!PSCommand#apply:"filter"}
{!PSStack:"source name -> file"}
{!PSStack:"source params name -> file"}
{!PSStack:"target name -> file"}
{!PSStack:"target params name -> file"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local name = vm.name_text(s[n])
  if not name then return nil, "typecheck" end
  local first, params = n - 1, nil
  if vm.composite_kind(s[first]) == "dict" then
    params, first = s[first], first - 1
    if first < 1 then return nil, "stackunderflow" end
  end
  local file, err = vm.streams.open(s[first], params, name)
  if not file then return nil, err end
  for i = n, first + 1, -1 do s[i] = nil end
  s[first] = file
  return true
end
return {name = "filter", apply = apply}
