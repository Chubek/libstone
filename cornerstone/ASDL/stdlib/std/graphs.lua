LIB = asdl.lib.new "std.graphs"

local C = asdl.lib.require("std.cfg")
local G = asdl.lib.require("std.graph.directed").Graph
local DU = asdl.lib.require("std.analysis.defuse")
local Flow = asdl.lib.require("std.semantics.controlflow")
local S = asdl.lib.require("std.collections.set").Set

local function graph(nodes)
    local g = G.new(nodes)
    g.edges = {}
    return g
end

-- Keep operand and branch labels even when endpoints coincide.
local function edge(g,a,b,kind,label)
    G.edge(g,a,b)
    g.edges[#g.edges+1] = {from=a,to=b,kind=kind,label=label}
end

function LIB.CFG(c)
    C.Validate(c)
    local g = graph(c.order)
    g.entry = c.entry
    for _,b in ipairs(c.order) do
        for arm,target in ipairs(c.blocks[b].term.targets) do
            edge(g,b,target,"flow",arm)
        end
    end
    return g
end

-- Add a predecessor for parameters so a loop backedge can kill or
-- supplement an incoming definition without redefining it every iteration.
function LIB.DFG(c)
    C.Validate(c)
    local entry = {}
    local init = {instrs={},term={op="jump",targets={c.entry}}}
    for _,name in ipairs(c.params or {}) do
        table.insert(init.instrs,{op="param",defs={name}})
    end
    local blocks,order = {[entry]=init},{entry}
    for _,b in ipairs(c.order) do
        blocks[b],order[#order+1] = c.blocks[b],b
    end
    local du = DU.DefUse(C.New(entry,blocks,order))
    local g = graph()
    g.sites,g.ids,g.parameters,g.missing = {},{},{},{}
    local function site(b,i,x)
        local id = #g.nodes+1
        G.add(g,id)
        g.sites[id] = {block=b,index=i,instruction=x}
        return id
    end
    for i,x in ipairs(init.instrs) do
        g.parameters[i] = site(nil,i,x)
    end
    for _,b in ipairs(c.order) do
        g.ids[b] = {}
        for i,x in ipairs(C.Instructions(blocks[b])) do
            g.ids[b][i] = site(b,i,x)
        end
    end
    for _,u in ipairs(du.uses) do
        local dest = g.ids[u.block][u.index]
        if #u.definitions==0 then table.insert(g.missing,u) end
        for _,id in ipairs(u.definitions) do
            local d = du.definitions[id]
            local src = d.block==entry and g.parameters[d.index] or g.ids[d.block][d.index]
            edge(g,src,dest,"data",{var=u.var,operand=u.operand})
        end
    end
    return g
end

function LIB.VDSG(c,dfg)
    local d = dfg or LIB.DFG(c)
    local g = graph()
    g.sites,g.definitions,g.uses = d.sites,{},{}
    local function record(map,v,id,slot)
        G.add(g,v)
        map[v] = map[v] or {}
        table.insert(map[v],{site=id,operand=slot})
    end
    for _,id in ipairs(d.nodes) do
        local x = d.sites[id].instruction
        for k,u in ipairs(x.uses or {}) do record(g.uses,u,id,k) end
        for k,v in ipairs(x.defs or {}) do
            record(g.definitions,v,id,k)
            for _,u in ipairs(x.uses or {}) do edge(g,u,v,"variable",id) end
        end
    end
    return g
end

function LIB.PDG(c,dfg)
    local d = dfg or LIB.DFG(c)
    local g = graph(d.nodes)
    g.sites,g.ids = d.sites,d.ids
    for _,e in ipairs(d.edges) do edge(g,e.from,e.to,e.kind,e.label) end
    local post = Flow.PostDominators(c)
    for _,b in ipairs(c.order) do
        local targets = c.blocks[b].term.targets
        if #targets>1 then
            local branch = d.ids[b][#d.ids[b]]
            for arm,succ in ipairs(targets) do
                for _,v in ipairs(c.order) do
                    -- A loop header can be control dependent on itself.
                    if post[succ] and post[succ][v] and (v==b or not post[b][v]) then
                        for _,id in ipairs(d.ids[v]) do edge(g,branch,id,"control",arm) end
                    end
                end
            end
        end
    end
    return g
end

local function functions(program)
    local list = {{name="entry",cfg=program.entry}}
    for i,c in ipairs(program.cases or {}) do
        table.insert(list,{name="case"..i,cfg=c})
    end
    for _,f in ipairs(program.functions or {}) do table.insert(list,f) end
    return list
end

local function localGraphs(c)
    local d = LIB.DFG(c)
    return {cfg=LIB.CFG(c),dfg=d,vdsg=LIB.VDSG(c,d),pdg=LIB.PDG(c,d)}
end

-- Inclusion constraints over allocation sites. A location can be a
-- register, a heap cell, a closure field, or a function return slot.
local function solve(program,parts,options)
    local o = options or {}
    local fs = functions(program)
    local pt,calls = graph(),graph()
    local regs,ret,byName,objects,sites = {},{},{},{},{}
    local sets,changed = {},false
    pt.registers,pt.objects,pt.sets = regs,objects,sets
    calls.targets = {}
    local function location(id)
        if not sets[id] then sets[id]={} G.add(pt,id) end
        return id
    end
    local function add(dst,obj)
        if not sets[dst][obj] then
            sets[dst][obj],changed = true,true
            edge(pt,dst,obj,"points-to")
        end
    end
    local function include(dst,src)
        for obj in pairs(sets[src]) do add(dst,obj) end
    end
    for i,f in ipairs(fs) do
        local n = f.name
        assert(type(n)=="string" and not byName[n],"invalid or duplicate function")
        byName[n],regs[n],calls.targets[n] = f.cfg,{},{}
        G.add(calls,n)
        ret[n] = location("return"..i)
        local d = parts[n].dfg
        local function reg(v)
            if not regs[n][v] then regs[n][v] = location("v"..i..":"..v) end
            return regs[n][v]
        end
        for _,id in ipairs(d.nodes) do
            local x = d.sites[id].instruction
            local s = {name=n,id=id,x=x,args={},defs={}}
            sites[#sites+1] = s
            for j,u in ipairs(x.uses or {}) do s.args[j]=reg(u) end
            for j,v in ipairs(x.defs or {}) do s.defs[j]=reg(v) end
            if x.op=="alloc" or x.op=="pack" or x.op=="tuple" then
                local obj = location("obj"..i..":"..id)
                s.object = obj
                objects[obj] = {name=n,site=id,variant=x.variant,fields={}}
                for j in ipairs(s.args) do
                    objects[obj].fields[j] = location(obj.."."..j)
                end
                add(assert(s.defs[1]),obj)
            end
        end
        for v,labels in pairs((o.seeds or {})[n] or {}) do
            for _,label in ipairs(labels) do
                local obj = location("external:"..label)
                objects[obj] = objects[obj] or {external=label,fields={}}
                add(reg(v),obj)
            end
        end
    end

    local function call(s,target,fields)
        local targets = calls.targets[s.name]
        targets[s.id] = targets[s.id] or {}
        if not targets[s.id][target] then
            targets[s.id][target] = true
            edge(calls,s.name,target,"call",s.id)
        end
        local callee = byName[target]
        if not callee then return end
        local params = callee.params or {}
        local function pass(i,src)
            include(regs[target][assert(params[i],"too many arguments")],src)
        end
        if fields then
            assert(#params==#fields+1,"bad dispatch arity")
            for j,src in ipairs(fields) do pass(j,src) end
            pass(#params,assert(s.args[2]))
        else
            assert(#params==#s.args,"bad call arity")
            for j,src in ipairs(s.args) do pass(j,src) end
        end
        if s.defs[1] then include(s.defs[1],ret[target]) end
    end
    repeat
        changed = false
        for _,s in ipairs(sites) do
            local op,a,d = s.x.op,s.args,s.defs[1]
            if s.object then
                for j,v in ipairs(a) do include(objects[s.object].fields[j],v) end
            elseif op=="copy" or op=="select" then
                for _,v in ipairs(a) do include(d,v) end
            elseif op=="store" then
                for obj in pairs(sets[a[1]]) do include(obj,a[2]) end
            elseif op=="load" then
                for obj in pairs(sets[a[1]]) do include(d,obj) end
            elseif op=="return" and a[1] then include(ret[s.name],a[1])
            elseif op=="call" then call(s,assert(s.x.callee,"missing callee"))
            elseif op=="dispatch" then
                for obj in pairs(sets[a[1]]) do
                    local desc = objects[obj]
                    if desc.variant then call(s,"case"..desc.variant,desc.fields) end
                end
            end
        end
    until not changed
    pt.returns = ret
    calls.unresolved = {}
    for _,s in ipairs(sites) do
        if s.x.op=="dispatch" and not calls.targets[s.name][s.id] then
            table.insert(calls.unresolved,{name=s.name,site=s.id})
        end
    end
    return pt,calls
end

-- Add potential store-to-load dependencies. Missing pointer information
-- cannot prove disjointness. Retain the edge in that case.
local function memory(part,pt,name)
    local stores,loads = {},{}
    for id,site in ipairs(part.dfg.sites) do
        local x = site.instruction
        if x.op=="store" or x.op=="load" then
            local list = x.op=="store" and stores or loads
            list[id] = pt.sets[pt.registers[name][x.uses[1]]]
        end
    end
    for _,a in ipairs(part.dfg.nodes) do
        if stores[a] then
            for _,b in ipairs(part.dfg.nodes) do
                local x,y = stores[a],loads[b]
                if y and (not next(x) or not next(y) or next(S.intersection(x,y))) then
                    edge(part.pdg,a,b,"memory")
                end
            end
        end
    end
end

function LIB.Generate(program,options)
    if program.blocks then program={entry=program} end
    local parts,order,inputs = {},{},{}
    for _,f in ipairs(functions(program)) do
        assert(not parts[f.name],"duplicate function")
        order[#order+1] = f.name
        parts[f.name],inputs[f.name] = localGraphs(f.cfg),f.cfg
    end
    local pt,calls = solve(program,parts,options)
    for _,name in ipairs(order) do memory(parts[name],pt,name) end
    return {functions=parts,order=order,inputs=inputs,pointsTo=pt,callgraph=calls}
end

function LIB.CallGraph(program,options)
    return LIB.Generate(program,options).callgraph
end

function LIB.PointsTo(program,options)
    return LIB.Generate(program,options).pointsTo
end

asdl.signlib(LIB)
return LIB
