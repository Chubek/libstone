-- Optional semantic types for schema-checked ASDL ASTs. No language rule or
-- type equivalence is inferred from constructor spelling.
LIB = asdl.lib.new "std.typed_ast"

local model_data = setmetatable({}, {__mode="k"})
local result_data = setmetatable({}, {__mode="k"})
local type_data = setmetatable({}, {__mode="k"})
local model_methods, result_methods = {}, {}
local function immutable()
    error("typed AST handle is immutable", 2)
end
local model_mt = {__index=model_methods, __newindex=immutable, __metatable=false}
local result_mt = {__index=result_methods, __newindex=immutable, __metatable=false}
local type_mt = {__newindex=immutable, __metatable=false,
    __tostring=function(t)
        local d=assert(type_data[t],"invalid semantic type")
        return d.spelling
    end}
local function integer(x,lo,hi,label)
    assert(math.type(x)=="integer" and x>=lo and x<=hi,label)
    return x
end
local function model(m)
    return (assert(model_data[m],"expected a typed AST model"))
end
local function checked(r)
    return (assert(result_data[r],"expected a checked typed AST"))
end
local function for_model(d,t)
    local data=type_data[t]
    assert(data and data.owner==d,"foreign or invalid semantic type")
    return data
end
local function valid_name(n)
    return type(n)=="string" and #n<=256 and n:match("^[a-zA-Z_][a-zA-Z_0-9%.%-]*$")
end

-- spec.types maps type constructors to arities. spec.rules maps every
-- structural ASDL type to a table of tag -> synthesis function; product
-- nodes use '@product'. Rules receive the frozen node and the typed context.
function LIB.Model(spec)
    assert(type(spec)=="table" and type(spec.types)=="table" and type(spec.rules)=="table",
        "expected typed AST model with types and rules")
    local d={types={},rules={},intern={},count=0,
        max_nodes=integer(spec.max_nodes or 100000,1,1000000,"invalid typed AST node budget"),
        max_depth=integer(spec.max_depth or 128,1,256,"invalid typed AST depth budget")}
    local n=0
    for name,arity in pairs(spec.types) do
        assert(valid_name(name),"invalid semantic type constructor")
        n=n+1;assert(n<=1024,"semantic type constructor limit")
        d.types[name]=integer(arity,0,64,"invalid semantic type constructor arity")
    end
    assert(n>0,"empty semantic type model")
    n=0
    for ty,tags in pairs(spec.rules) do
        assert(type(ty)=="string" and type(tags)=="table","invalid semantic rule group")
        local group={}
        for tag,fn in pairs(tags) do
            n=n+1;assert(n<=65536,"semantic rule limit")
            assert(type(tag)=="string" and type(fn)=="function","invalid semantic rule")
            group[tag]=fn
        end
        d.rules[ty]=group
    end
    local m=setmetatable({},model_mt)
    model_data[m]=d
    return m
end

function model_methods:type(name,...)
    local d=model(self)
    local arity=d.types[name]
    assert(arity~=nil,"unknown semantic type constructor")
    assert(select('#',...)==arity,"semantic type constructor arity mismatch: "..name)
    local args={...}
    local spelling=name
    local depth=1
    if arity>0 then
        local pieces={}
        for i=1,arity do
            local arg=for_model(d,args[i])
            pieces[i]=arg.spelling
            depth=math.max(depth,arg.depth+1)
        end
        spelling=spelling.."<"..table.concat(pieces,",")..">"
    end
    assert(#spelling<=4096 and depth<=64,"semantic type complexity limit")
    if not d.intern[spelling] then
        d.count=d.count+1;assert(d.count<=100000,"interned semantic type limit")
        local token=setmetatable({},type_mt)
        type_data[token]={owner=d,name=name,args=args,spelling=spelling,depth=depth}
        d.intern[spelling]=token
    end
    return d.intern[spelling]
end
function LIB.Spelling(t)
    return assert(type_data[t],"invalid semantic type").spelling
end
function LIB.Describe(t)
    local d=assert(type_data[t],"invalid semantic type")
    return {constructor=d.name,arguments={table.unpack(d.args)},spelling=d.spelling}
end
function model_methods:equal(a,b)
    local d=model(self)
    for_model(d,a);for_model(d,b)
    return a==b
end

-- Checks all reachable structural nodes. Synthesis is bottom-up; explicit
-- rules can close over a prior binding/scope analysis. Immutable structural
-- input prevents stale typing from an in-place mutation after validation.
function model_methods:check(root)
    local d=model(self)
    assert(asdl.isnode(root) and asdl.validate(root),"invalid ASDL tree")
    asdl.freeze(root)
    local facts, ordered, active={}, {}, {}
    local visited=0
    local ctx={
        type=function(name,...) return model_methods.type(self,name,...) end,
        type_of=function(node)
            return (assert(facts[node],"semantic child not yet typed"))
        end,
        same=function(a,b) return model_methods.equal(self,a,b) end,
        require_same=function(a,b,message)
            assert(model_methods.equal(self,a,b),message or "semantic type mismatch")
            return a
        end,
    }
    local function visit(node,depth)
        assert(depth<=d.max_depth and not active[node],"typed AST cycle/depth limit")
        if facts[node] then return facts[node] end
        visited=visited+1;assert(visited<=d.max_nodes,"typed AST node limit")
        active[node]=true
        for _,child in ipairs(asdl.children(node)) do visit(child,depth+1) end
        local ty,tag=asdl.type(node),asdl.tag(node) or "@product"
        local rule=d.rules[ty] and d.rules[ty][tag]
        assert(rule,"missing semantic type rule for "..ty.."."..tag)
        local t=rule(node,ctx)
        for_model(d,t)
        active[node]=nil;facts[node]=t
        ordered[#ordered+1]=node
        return t
    end
    visit(root,1)
    local result=setmetatable({},result_mt)
    result_data[result]={model=self,root=root,facts=facts,order=ordered}
    return result
end
function result_methods:type_of(node)
    return (assert(checked(self).facts[node],"node not reachable in this checked tree"))
end
function result_methods:root()
    return checked(self).root
end
function result_methods:entries()
    local d=checked(self)
    local out={}
    for i,node in ipairs(d.order) do
        out[i]={node=node,type=d.facts[node]}
    end
    return out
end
function result_methods:root_type()
    local d=checked(self)
    return d.facts[d.root]
end

-- The transform receives the root and checked input. It may use any native
-- ASDL transformation tools; root structural type and semantic type must be
-- preserved. Every new node is rechecked, not validated using stale facts.
-- This is type preservation, NOT proof of behavioral equivalence.
function LIB.Transform(before,fn)
    local old=checked(before)
    assert(type(fn)=="function","expected a typed transform callback")
    local next_root=assert(fn(old.root,before),"typed transform returned nil")
    assert(asdl.isnode(next_root) and asdl.type(next_root)==asdl.type(old.root),
           "typed transform changed structural root type")
    local after=model_methods.check(old.model,next_root)
    assert(model_methods.equal(old.model,result_methods.root_type(before),
                               result_methods.root_type(after)),
           "typed transform changed semantic root type")
    return after
end
function LIB.Rewrite(before,rule,order)
    local R=asdl.lib.require("std.rewrite").Rewrite
    local S=asdl.lib.require("std.sourcemap")
    local origin=S.New()
    assert(order==nil or order=="bottom_up" or order=="top_down","invalid rewrite order")
    local fn=order=="top_down" and R.top_down or R.bottom_up
    return LIB.Transform(before,function(root) return fn(root,rule,origin) end), origin
end

asdl.signlib(LIB)
return LIB
