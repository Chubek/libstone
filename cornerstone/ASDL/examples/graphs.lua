local Frontend = asdl.lib.require("std.frontend")
local Analysis = asdl.lib.require("std.analysis.program")
local Dot = asdl.lib.require("std.format.dot")
local source = arg[1] or "let inc x = x + 1 in if 2 < 3 then inc(41) else 0"
local _,stages = Frontend.Compile(source,{graphAnalysis=true})
local name = arg[2] or "entry"
local part = assert(stages.graphs.functions[name],"unknown function")
local pdg = part.pdg
local seeds = {}
for _,id in ipairs(pdg.nodes) do
    if pdg.sites[id].instruction.op=="return" then table.insert(seeds,id) end
end
local slice = Analysis.Slice(pdg,seeds)
print(Dot.DependencyGraph(pdg,function(id)
    local site = pdg.sites[id]
    local x = site.instruction
    return (slice[id] and "* " or "")..id.." "..(x.code or x.op)
end))
