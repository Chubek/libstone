-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/ashow/index.html sha256=a314b7061f3e5b63209cafcbc0284b4b13fe82f9930e624a072bd782be8d2c9a
{!PSCommand#apply:"ashow"}
{!PSStack:"ax ay string ->"}
local function apply(vm)
  return vm.font_resources.spaced_text("ashow")
end
return {name = "ashow", apply = apply}
