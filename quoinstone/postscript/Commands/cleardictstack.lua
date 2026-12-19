-- Reference: PostScript Language Reference, third edition, cleardictstack (p. 541), §3.4; guide page absent.
{!PSCommand#apply:"cleardictstack"}
{!PSStack:" ->"}
local function apply(vm)
  local ds = vm.dictionaries
  for i = #ds, vm.dict_base + 1, -1 do ds[i] = nil end
  return true
end
return {name = "cleardictstack", apply = apply}
