-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/kshow/index.html sha256=c1917c39bd322ffa71d636190f6bbd7f471613ee7a6f9322e71d4289638cb8e9
{!PSCommand#apply:"kshow"}
{!PSStack:"proc string ->"}
local function apply(vm)
  return vm.font_resources.callback_text("between")
end
return {name = "kshow", apply = apply}
