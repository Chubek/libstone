-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/makefont/index.html sha256=a6621e703f30e2877d4b964b8fc10e3e215e595367f9b8cbe3e070d39cf67174
{!PSCommand#apply:"makefont"}
{!PSStack:"font matrix -> font"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local font, err = vm.font_resources.transform(s[n - 1], s[n])
  if not font then return nil, err end
  s[n - 1], s[n] = font, nil
  return true
end
return {name = "makefont", apply = apply}
