-- Reference: PostScript Language Reference, third edition, `file` (p. 587) and §3.8.3; guide page absent.
{!PSCommand#apply:"file"}
{!PSStack:"filename access -> file"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local filename, access = s[n - 1], s[n]
  if vm.composite_kind(filename) ~= "string" or vm.composite_kind(access) ~= "string" then
    return nil, "typecheck"
  end
  if not filename.readable or not access.readable then return nil, "invalidaccess" end
  if vm.composite_bytes(filename) ~= "%stdout" or vm.composite_bytes(access) ~= "w" then
    return nil, "invalidfileaccess"
  end
  s[n - 1], s[n] = vm.stdout(), nil
  return true
end
return {name = "file", apply = apply}
