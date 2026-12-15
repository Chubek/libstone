-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/closepath/index.html sha256=39240725ed93c85dc6a4bc3b1c0e9bae7cdd6152000b280f0f511eab4a980803
{!PSCommand#apply:"closepath"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.path_command("closepath")
end
return {name = "closepath", apply = apply}
