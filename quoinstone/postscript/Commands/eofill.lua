-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/eofill/index.html sha256=42d3d23040fcb7494471662ab31cd34c80b365181f40bfb4b21461f53f976472
{!PSCommand#apply:"eofill"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.paint("eofill")
end
return {name = "eofill", apply = apply}
