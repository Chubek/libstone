-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/quit/index.html sha256=72baa1ed797ae29f7cdb827b9b2b06961cc78bc6d3c71354b966c6c444408160
{!PSCommand#apply:"quit"}
{!PSStack:"-- -> --"}
local function apply(vm)
  vm.quit_requested = true
  return true
end
return {name = "quit", apply = apply}
