-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/search/index.html sha256=0e3861142e0995163ed9a541293ecb4910856601ba0c0a18365867704a926be3
{!PSCommand#apply:"search"}
{!PSStack:"string seek -> post match pre true"}
{!PSStack:"string seek -> string false"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 2 then return nil, "stackunderflow" end
  local text, seek = s[top - 1], s[top]
  if vm.composite_kind(text) ~= "string" or vm.composite_kind(seek) ~= "string" then
    return nil, "typecheck"
  end
  if not text.readable or not seek.readable then return nil, "invalidaccess" end
  local found = nil
  for start = 0, text.length - seek.length do
    local match = true
    for i = 1, seek.length do
      if text.data[text.offset + start + i] ~= seek.data[seek.offset + i] then
        match = false
        break
      end
    end
    if match then found = start; break end
  end
  if found == nil then s[top] = false; return true end
  if vm.limit and top + 2 > vm.limit then return nil, "stackoverflow" end
  s[top - 1] = vm.composite_view(text, found + seek.length, text.length - found - seek.length)
  s[top] = vm.composite_view(text, found, seek.length)
  s[top + 1] = vm.composite_view(text, 0, found)
  s[top + 2] = true
  return true
end
return {name = "search", apply = apply}
