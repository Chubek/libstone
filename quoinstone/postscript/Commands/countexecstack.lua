-- Reference: PostScript Language Reference, third edition, countexecstack (p. 551), §3.4; guide page absent.
{!PSCommand#apply:"countexecstack"}
{!PSStack:" -> int"}
local function apply(vm)
  local s = vm.stack
  if #s >= vm.limit then return nil, "stackoverflow" end
  s[#s + 1] = #vm.execution
  return true
end
return {name = "countexecstack", apply = apply}
