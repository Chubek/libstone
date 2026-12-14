LIB = asdl.lib.new "std.frontend_lower"

local I = asdl.lib.require("std.ir")
local CFG = asdl.lib.require("std.cfg")

-- Each constructor carries the captured values in the order of its case parameters.
function LIB.Defunctionalize(program)
    local tags, cases = {}, {}
    for i,f in ipairs(program.functions) do tags[f.name] = i end
    local function go(x)
        if x.tag=="closure" then
            return {tag="pack",variant=assert(tags[x.code]),args=x.captures}
        elseif x.tag=="invoke" then
            return {tag="dispatch",args={go(x.closure),go(x.arg)}}
        end
        assert(x.tag~="app" and x.tag~="lambda","expected closure-converted IR")
        return I.Map(x,go)
    end
    for i,f in ipairs(program.functions) do
        cases[i] = {params={table.unpack(f.captures)},body=go(f.body)}
        cases[i].params[#f.captures+1] = f.param
    end
    return {entry=go(program.body),cases=cases}
end

local function lower(root,params)
    local blocks,order,serial = {},{},0
    local function block()
        local id = "b"..(#order+1)
        order[#order+1] = id
        blocks[id] = {instrs={}}
        return id
    end
    local current = block()
    local function emit(op,uses,dest,extra)
        if not dest then
            serial = serial+1
            dest = "$reg"..serial
        end
        local ins = extra or {}
        ins.op,ins.uses,ins.defs = op,uses,{dest}
        local list = blocks[current].instrs
        list[#list+1] = ins
        return dest
    end
    local function go(x)
        if x.tag=="var" then return x.name end
        if x.tag=="const" then return emit("const",{},nil,{value=x.value}) end
        if x.tag=="let" then
            emit("copy",{go(x.value)},x.name)
            return go(x.body)
        end
        if x.tag=="if" then
            local cond = go(x.cond)
            local yes,no,join = block(),block(),block()
            blocks[current].term = {op="branch",uses={cond},targets={yes,no}}
            local function arm(id,body,dest)
                current = id
                local result = emit("copy",{go(body)},dest)
                blocks[current].term = {op="jump",targets={join},uses={}}
                return result
            end
            local result = arm(yes,x.yes)
            arm(no,x.no,result)
            current = join
            return result
        end
        local uses = {}
        for i,a in ipairs(x.args) do uses[i] = go(a) end
        if x.tag=="prim" then return emit("primitive",uses,nil,{code=x.op}) end
        assert(x.tag=="tuple" or x.tag=="pack" or x.tag=="dispatch","invalid first-order IR")
        return emit(x.tag,uses,nil,{variant=x.variant})
    end
    local result = go(root)
    blocks[current].term = {op="return",uses={result},targets={}}
    local cfg = CFG.New(order[1],blocks,order)
    cfg.params = params
    return cfg
end

function LIB.Lower(program)
    local out = {entry=lower(program.entry,{}),cases={}}
    for i,c in ipairs(program.cases) do out.cases[i] = lower(c.body,c.params) end
    return out
end

function LIB.Verify(program)
    local function check(cfg)
        CFG.Validate(cfg)
        for _,id in ipairs(cfg.order) do
            local b = cfg.blocks[id]
            local t = b.term
            local arity = ({branch=2,jump=1,["return"]=0})[t.op]
            assert(arity==#t.targets and #t.uses==(arity==1 and 0 or 1),"bad terminator")
            for _,ins in ipairs(b.instrs) do
                assert(#ins.defs==1 and type(ins.uses)=="table","bad instruction")
                if ins.op=="pack" then
                    local c = assert(program.cases[ins.variant],"missing dispatch case")
                    assert(#c.params==#ins.uses+1,"capture arity mismatch")
                elseif ins.op=="dispatch" then
                    assert(#ins.uses==2 and #program.cases>0,"invalid dispatch")
                elseif ins.op=="primitive" then assert(type(ins.code)=="string")
                elseif ins.op=="copy" then assert(#ins.uses==1)
                elseif ins.op=="const" then assert(ins.value~=nil and #ins.uses==0)
                else assert(ins.op=="tuple","unknown instruction") end
            end
        end
    end
    check(program.entry)
    for _,c in ipairs(program.cases) do check(c) end
    return true
end

asdl.signlib(LIB)
return LIB
