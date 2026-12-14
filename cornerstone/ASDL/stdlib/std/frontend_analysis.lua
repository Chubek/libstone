LIB = asdl.lib.new "std.frontend_analysis"

local I = asdl.lib.require("std.ir")
local S = asdl.lib.require("std.collections.set").Set
local Effects = asdl.lib.require("std.semantics.effects")
local Closures = asdl.lib.require("std.semantics.closures")

local known = {["int.add"]=true,["int.sub"]=true,["int.mul"]=true,
               ["int.div"]=true,["int.lt"]=true,["int.eq"]=true}

function LIB.Analyze(root,options)
    local o = options or {}
    local captures, loans, moved, live, effects = {},{},{},{},{}
    local function use(name)
        assert(not moved[name],"use after move of "..name)
    end
    local function visit(x,context)
        if x.tag=="var" then
            use(x.name)
            assert(not live[x.name] or context=="read","escaping borrow "..x.name)
        elseif x.tag=="lambda" then
            captures[x] = Closures.Captures(x)
            for _,n in ipairs(captures[x]) do
                use(n)
                assert(not live[n],"captured borrow "..n)
            end
            local outer = moved
            moved = S.copy(outer)
            visit(x.body)
            for _,n in ipairs(captures[x]) do
                assert(not moved[n],"reusable closure moves capture "..n)
            end
            moved = outer
        elseif x.tag=="let" then
            local owner = visit(x.value,"binding")
            if owner then
                live[x.name],loans[x.name] = owner,owner
            end
            visit(x.body,context=="read" and "read" or nil)
            live[x.name] = nil
        elseif x.tag=="if" then
            visit(x.cond)
            local before = S.copy(moved)
            visit(x.yes)
            local yes = moved
            moved = before
            visit(x.no)
            moved = S.union(yes,moved)
        elseif x.tag=="prim" then
            local rule = (o.operations or {})[x.op] or {}
            local summary = rule.effects
            if not summary then
                summary = known[x.op] and {} or {unknown=true}
            end
            effects = S.union(effects,summary)
            if rule.borrow then
                assert(context=="binding" and #x.args==1 and x.args[1].tag=="var",
                    "borrow requires a lexical binding and one owner")
                visit(x.args[1])
                return x.args[1].name
            end
            for i,a in ipairs(x.args) do
                local mode = (rule.modes or {})[i]
                visit(a,mode)
                if mode=="move" or mode=="write" then
                    assert(a.tag=="var","expected owned variable")
                    for _,owner in pairs(live) do
                        assert(owner~=a.name,"conflicting loan on "..owner)
                    end
                    if mode=="move" then moved[a.name] = true end
                end
            end
        elseif x.tag=="app" then
            effects.unknown = true
            visit(x.fn)
            visit(x.arg)
        elseif x.tag=="tuple" then
            for _,a in ipairs(x.args) do visit(a) end
        else assert(x.tag=="const","invalid expression") end
    end
    visit(root)
    if o.allowed then assert(Effects.Allowed(effects,o.allowed),"disallowed effects") end
    return {captures=captures,loans=loans,moved=moved,effects=effects}
end

function LIB.Canonicalize(root)
    local function visit(x)
        local y = I.Map(x,visit)
        if y.tag=="prim" and (y.op=="int.add" or y.op=="int.mul") and
            #y.args==2 and y.args[1].tag=="const" and y.args[2].tag=="var" then
            y.args[1],y.args[2] = y.args[2],y.args[1]
        end
        return y
    end
    return visit(root)
end

asdl.signlib(LIB)
return LIB
