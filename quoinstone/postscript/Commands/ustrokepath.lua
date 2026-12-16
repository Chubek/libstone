-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/ustrokepath/index.html sha256=1efbc92cd94976acf397b4c051290284fa0b85888bdfb40672e0f02d11cf76d0
{!PSCommand#apply:"ustrokepath"}
{!PSStack:"userpath ->"}
{!PSStack:"userpath matrix ->"}
local function apply(vm)
  return vm.graphics.user_stroke_path()
end
return {name = "ustrokepath", apply = apply}
