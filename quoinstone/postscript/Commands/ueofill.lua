-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/ueofill/index.html sha256=0e1e68065880c43b0566c99f602ab2b4a1ea8d99de4bcf1202ca44d5d645b281
{!PSCommand#apply:"ueofill"}
{!PSStack:"userpath ->"}
local function apply(vm)
  return vm.graphics.user_paint("eofill")
end
return {name = "ueofill", apply = apply}
