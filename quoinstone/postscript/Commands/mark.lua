-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/mark/index.html sha256=6a32f8f863cc8f417604dd0b5a6f6f7c52c3b0f0c85fb913b292811123ec63bb
{!PSCommand#apply:"mark"}
{!PSStack:"-- -> mark"}
local function apply(vm)
  local s = vm.stack
  if vm.limit and #s >= vm.limit then return nil, "stackoverflow" end
  s[#s + 1] = vm.mark
  return true
end
return {name = "mark", apply = apply}
