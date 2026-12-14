LIB = asdl.lib.new "std.frontend_types"

local I = asdl.lib.require("std.ir")
local H = asdl.lib.require("std.types.hm")
local E = asdl.lib.require("std.semantics.environment").Env
local C = asdl.lib.require("std.types.constraints")

local defaults = {}
for op,name in pairs({["+"]="add",["-"]="sub",["*"]="mul",["/"]="div",
                      ["<"]="lt",["=="]="eq"}) do
    local result = (op=="<" or op=="==") and "bool" or "int"
    defaults[op] = {{args={"int","int"},result=result,code="int."..name}}
end

function LIB.CheckKind(t,kinds)
    t = H.Prune(t)
    if t.kind=="var" then return true end
    if t.kind=="named" then
        local arity = (kinds or {})[t.name] or
            ({int=0,bool=0,string=0,real=0,unit=0,descriptor=0})[t.name]
        assert(arity==#t.args,"unknown or ill-applied type "..t.name)
    else
        assert(t.kind=="tuple" or (t.kind=="arrow" and #t.args==2),"bad type")
    end
    for _,a in ipairs(t.args) do LIB.CheckKind(a,kinds) end
    return true
end

function LIB.ResolveOverload(op,args,options)
    local candidates = (options.overloads or {})[op] or defaults[op]
    local selected
    for _,c in ipairs(assert(candidates,"unknown operator "..op)) do
        local ok = #args==#c.args
        for i,t in ipairs(args) do
            t = H.Prune(t)
            ok = ok and (t.kind=="var" or (t.kind=="named" and t.name==c.args[i]))
        end
        if ok then
            assert(not selected,"ambiguous overload "..op)
            selected = c
        end
    end
    return assert(selected,"no matching overload "..op)
end

function LIB.Infer(root,options)
    local o = options or {}
    local types,ops,schemes,bindings,constraints = {},{},{},{},{}
    local function equal(a,b,x)
        local batch = C.New()
        C.Equal(batch,a,b)
        constraints[#constraints+1] = {node=x,left=a,right=b}
        C.Solve(batch)
    end
    local function infer(x,env,scope)
        local t,tag = nil,x.tag
        if tag=="const" then
            local kind = ({boolean="bool",string="string",number="int"})[type(x.value)]
            if kind=="int" and math.type(x.value)=="float" then kind="real" end
            t = H.Named(assert(kind,"invalid literal"))
        elseif tag=="var" then
            local scheme = E.lookup_value(env,x.name)
            bindings[x] = scope[x.name] or scheme
            t = H.Instantiate(scheme)
        elseif tag=="let" or tag=="lambda" then
            local name = x.param or x.name
            local s
            if tag=="let" then
                local value = infer(x.value,env,scope)
                s = x.value.tag=="lambda" and H.Generalize(env,value) or H.Mono(value)
            else s = H.Mono(H.Fresh()) end
            schemes[x] = s
            local old = scope[name]
            scope[name] = x
            local body = infer(x.body,E.bind_value(env,name,s),scope)
            scope[name] = old
            t = tag=="let" and body or H.Arrow(s.type,body)
        elseif tag=="app" then
            local f = infer(x.fn,env,scope)
            local a = infer(x.arg,env,scope)
            t = H.Fresh()
            equal(f,H.Arrow(a,t),x)
        elseif tag=="if" then
            equal(infer(x.cond,env,scope),H.Named("bool"),x.cond)
            t = infer(x.yes,env,scope)
            equal(t,infer(x.no,env,scope),x)
        else
            assert(tag=="prim" or tag=="tuple","unexpected core node "..tag)
            local args = {}
            for i,a in ipairs(x.args) do args[i] = infer(a,env,scope) end
            if tag=="tuple" then t = H.Tuple(args)
            elseif x.op=="typeOf" then
                assert(#args==1,"typeOf expects one argument")
                t = H.Named("descriptor")
            else
                local c = LIB.ResolveOverload(x.op,args,o)
                for i,a in ipairs(args) do equal(a,H.Named(c.args[i]),x) end
                ops[x] = c
                t = H.Named(c.result)
            end
        end
        LIB.CheckKind(t,o.kinds)
        types[x] = t
        return t
    end
    local result = infer(root,o.env or E.new(),{})
    if o.expected then
        LIB.CheckKind(o.expected,o.kinds)
        equal(result,H.Instantiate(H.Generalize(E.new(),o.expected)),root)
    end
    return {root=root,result=result,types=types,ops=ops,schemes=schemes,
            bindings=bindings,constraints=constraints}
end

-- Duplicate only let-bound function values. Each occurrence gets fresh binders
-- and independent type variables on the next inference pass.
function LIB.Specialize(info)
    local function visit(x)
        local y = I.Map(x,visit)
        if x.tag=="let" and #info.schemes[x].quantified>0 then
            return I.Substitute(y.body,y.name,y.value)
        end
        return y
    end
    return I.Alpha(visit(info.root))
end

function LIB.Reify(t,layouts)
    t = H.Prune(t)
    assert(not next(H.Free(t)),"cannot reify unresolved type")
    local name = H.Pretty(t)
    local layout = (layouts or {})[name]
    if layout then return I.Tuple({I.Const(name),I.Const(layout.size),I.Const(layout.align)}) end
    return I.Tuple({I.Const(name)})
end

function LIB.Elaborate(info,layouts)
    local function visit(x)
        local y = I.Map(x,visit)
        if x.tag=="prim" and x.op=="typeOf" then
            -- Strict evaluation, including any effects of the operand.
            return I.Let("$discard",y.args[1],LIB.Reify(info.types[x.args[1]],layouts))
        end
        if info.ops[x] then y.op = assert(info.ops[x].code,"missing implementation") end
        if x.tag=="var" then y=I.Var(x.name) end
        if x.tag=="const" then y=I.Const(x.value) end
        y.typeName = H.Pretty(info.types[x])
        return y
    end
    return visit(info.root)
end

asdl.signlib(LIB)
return LIB
