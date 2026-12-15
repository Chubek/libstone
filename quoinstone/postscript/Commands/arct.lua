-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/arct/index.html sha256=252d6f8a4f5944d677b0cbc8fd6d6ec40c24817c2c954ff7763b8e2d11ce2021
{!PSCommand#apply:"arct"}
{!PSStack:"x1 y1 x2 y2 r ->"}
local function apply(vm)
  return vm.graphics.tangent("arct")
end
return {name = "arct", apply = apply}
