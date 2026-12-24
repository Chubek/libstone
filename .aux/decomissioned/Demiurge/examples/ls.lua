{!Demiurge:"ls"}
local ls = ldemiurge.profiles.create("Unix", "CLI")
ls:import("Lists")
ls:option("path", ".", "Directory")
ls:flag("all", "-a", "--all", "Include hidden names")
ls:let("names", "entries", "path", "all")
ls:let("sorted", "sort", "names")
ls:emit("sorted")
return ls
