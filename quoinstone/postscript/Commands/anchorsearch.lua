-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/anchorsearch/index.html sha256=7ebb85684f9e22944927aea7b98c3c83b25afd790083f999974b880b441de91e
{!PSCommand#apply:"anchorsearch"}
{!PSStack:"string seek -> post match true"}
{!PSStack:"string seek -> string false"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 2 then return nil, "stackunderflow" end
  local text, seek = s[top - 1], s[top]
  if vm.composite_kind(text) ~= "string" or vm.composite_kind(seek) ~= "string" then
    return nil, "typecheck"
  end
  if not text.readable or not seek.readable then return nil, "invalidaccess" end
  local match = seek.length <= text.length
  if match then
    for i = 1, seek.length do
      if text.data[text.offset + i] ~= seek.data[seek.offset + i] then
        match = false
        break
      end
    end
  end
  if not match then s[top] = false; return true end
  if vm.limit and top + 1 > vm.limit then return nil, "stackoverflow" end
  s[top - 1] = vm.composite_view(text, seek.length, text.length - seek.length)
  s[top] = vm.composite_view(text, 0, seek.length)
  s[top + 1] = true
  return true
end
return {name = "anchorsearch", apply = apply}
