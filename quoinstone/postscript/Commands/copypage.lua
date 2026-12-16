-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/copypage/index.html sha256=cc74a91700e5c883441d17cc9524743cb8d1e618f90fed3f6318c3abd4e76392
{!PSCommand#apply:"copypage"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.output_page("copypage")
end
return {name = "copypage", apply = apply}
