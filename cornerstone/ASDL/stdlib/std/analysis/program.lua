LIB = asdl.lib.new "std.analysis.program"

local G = asdl.lib.require("std.graph.directed").Graph
local R = asdl.lib.require("std.graph.reachability")
local SCC = asdl.lib.require("std.graph.scc")
local S = asdl.lib.require("std.collections.set").Set
local F = asdl.lib.require("std.semantics.controlflow")
local L = asdl.lib.require("std.analysis.liveness")
local D = asdl.lib.require("std.analysis.dataflow")
local Graphs = asdl.lib.require("std.graphs")

-- Seeds are included. Filter by edge kind before traversing so two
-- differently labelled edges with the same endpoints stay independent.
function LIB.Slice(graph,seeds,direction,kinds)
    assert(direction==nil or direction=="backward" or direction=="forward","bad slice direction")
    if kinds then
        local filtered = G.new(graph.nodes)
        for _,e in ipairs(graph.edges) do
            if kinds[e.kind] then G.edge(filtered,e.from,e.to) end
        end
        graph = filtered
    end
    if direction~="forward" then graph=G.reverse(graph) end
    return R.Reachable(graph,seeds)
end

function LIB.Chop(graph,sources,sinks)
    local from = LIB.Slice(graph,sources,"forward")
    local to = LIB.Slice(graph,sinks,"backward")
    return S.intersection(from,to)
end

function LIB.Dependencies(part,name)
    return LIB.Slice(part.vdsg,{name},"backward")
end

function LIB.Alias(pt,f,x,h,y)
    local a = assert(pt.registers[f][x],"unknown variable")
    local b = assert(pt.registers[h][y],"unknown variable")
    local common = S.intersection(pt.sets[a],pt.sets[b])
    if next(common) then return "may",common end
    if not next(pt.sets[a]) or not next(pt.sets[b]) then return "unknown",common end
    return "disjoint-model",common
end

-- Follow stored pointers and captured fields from observable roots.
function LIB.Escaping(pt,roots)
    local queue,seen = {},{}
    local function enqueue(v)
        if not seen[v] then seen[v]=true queue[#queue+1]=v end
    end
    for _,root in ipairs(roots or {pt.returns.entry}) do enqueue(root) end
    for obj,desc in pairs(pt.objects) do if desc.external then enqueue(obj) end end
    local i,out = 1,{}
    while i<=#queue do
        local loc = queue[i]
        i=i+1
        for obj in pairs(assert(pt.sets[loc],"unknown escape root")) do enqueue(obj) end
        if pt.objects[loc] then
            out[loc]=true
            for _,field in ipairs(pt.objects[loc].fields) do enqueue(field) end
        end
    end
    return out
end

local function cycles(g)
    local groups = {}
    for _,group in ipairs(SCC.Tarjan(g)) do
        local v = group[1]
        if #group>1 or S.new(g.out[v])[v] then groups[#groups+1]=group end
    end
    return groups
end

-- May-be-undefined is a union problem, including the path on which a
-- branch skips a definition. Ignore blocks unreachable from this entry.
local function uninitialized(c,p,reachable)
    local initial = S.difference(S.new(p.vdsg.nodes),S.new(c.params))
    local function scan(b,input,issues)
        local missing = S.copy(input)
        for _,id in ipairs(p.dfg.ids[b]) do
            local x = p.dfg.sites[id].instruction
            if issues then
                for j,u in ipairs(x.uses or {}) do
                    if missing[u] then
                        issues[#issues+1] = {site=id,var=u,operand=j}
                    end
                end
            end
            for _,v in ipairs(x.defs or {}) do missing[v]=nil end
        end
        return missing
    end
    local ins = D.Forward(p.cfg,{boundary={[c.entry]=initial},bottom=function() return {} end,
        transfer=scan,join=S.union,equal=S.equal})
    local out = {}
    for _,b in ipairs(c.order) do if reachable[b] then scan(b,ins[b],out) end end
    return out
end

function LIB.Function(c,p)
    local reachable = R.Reachable(p.cfg,{c.entry})
    local liveIn,liveOut = L.Liveness(c)
    local unused,nonexiting = {},{}
    local post = F.PostDominators(c)
    for _,b in ipairs(c.order) do
        if reachable[b] and not post[b] then nonexiting[#nonexiting+1]=b end
    end
    for _,id in ipairs(p.dfg.nodes) do
        local site = p.dfg.sites[id]
        if (site.block==nil or reachable[site.block]) and
           #(site.instruction.defs or {})>0 and #p.dfg.out[id]==0 then
            unused[#unused+1]=id
        end
    end
    return {reachable=reachable,unreachable=F.Unreachable(c),nonexiting=nonexiting,
        dominators=F.Dominators(c),postdominators=post,loops=F.Loops(c),
        liveIn=liveIn,liveOut=liveOut,interference=L.Interference(c),
        variableCycles=cycles(p.vdsg),dataCycles=cycles(p.dfg),
        uninitialized=uninitialized(c,p,reachable),unusedResults=unused}
end

function LIB.Analyze(bundle,options)
    local o = options or {}
    local calls = bundle.callgraph
    local reached = R.Reachable(calls,o.entries or {"entry"})
    local out = {functions={},reachable=reached,uncalled={},recursion=cycles(calls),
        unresolved=calls.unresolved,escaping=LIB.Escaping(bundle.pointsTo,o.roots),
        external={},slices={}}
    for _,n in ipairs(bundle.order) do
        out.functions[n] = LIB.Function(bundle.inputs[n],bundle.functions[n])
        if not reached[n] then table.insert(out.uncalled,n) end
    end
    for _,n in ipairs(calls.nodes) do
        if not bundle.functions[n] then table.insert(out.external,n) end
    end
    for i,q in ipairs(o.queries or {}) do
        local p = assert(bundle.functions[q.name or "entry"],"unknown function")
        local g = assert(p[q.graph or "pdg"],"unknown graph")
        out.slices[i] = LIB.Slice(g,q.seeds,q.direction,q.kinds)
    end
    return out
end

function LIB.Run(program,options)
    local bundle = Graphs.Generate(program,options)
    return LIB.Analyze(bundle,options),bundle
end

asdl.signlib(LIB)
return LIB
