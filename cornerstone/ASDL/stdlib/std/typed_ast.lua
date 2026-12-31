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

-- Declarative semantic signatures: a string names a nullary type or
-- ?variable; a table {constructor, arg1, ...} is a composite type.
local function copy_pattern(t,depth)
    assert(depth<=64,"type pattern depth limit")
    if type(t)=="string" then
        assert(valid_name(t) or (t:sub(1,1)=="?" and valid_name(t:sub(2))),"invalid type pattern")
        return t
    end
    assert(type(t)=="table" and valid_name(t[1]) and #t<=65,"invalid composite type pattern")
    local r={t[1]}
    for i=2,#t do r[i]=copy_pattern(t[i],depth+1) end
    return r
end
local function unify(p,t,bindings)
    if type(p)=="string" and p:sub(1,1)=="?" then
        assert(not bindings[p] or bindings[p]==t,"semantic type variable mismatch: "..p)
        bindings[p]=t
    else
        local d=assert(type_data[t],"invalid semantic type")
        if type(p)=="string" then assert(d.name==p and #d.args==0,"semantic type mismatch: "..p)
        else
            assert(d.name==p[1] and #d.args==#p-1,"semantic type constructor mismatch")
            for i=2,#p do unify(p[i],d.args[i-1],bindings) end
        end
    end
end
local function instantiate(p,bindings,ctx)
    if type(p)=="string" then
        if p:sub(1,1)=="?" then return assert(bindings[p],"unbound semantic type variable: "..p) end
        return ctx.type(p)
    end
    local args={}
    for i=2,#p do args[#args+1]=instantiate(p[i],bindings,ctx) end
    return ctx.type(p[1],table.unpack(args))
end
local function compile_rule(rule)
    if type(rule)=="function" then return {synthesize=rule,effects={"unknown"}} end
    assert(type(rule)=="table","invalid semantic rule")
    local effects={}
    if rule.effects==nil then effects[1]="unknown"
    else
        assert(type(rule.effects)=="table","effects must be a list")
        for i,e in ipairs(rule.effects) do
            assert(valid_name(e) and i<=256,"invalid semantic effect")
            effects[i]=e
        end
    end
    if rule.synthesize then
        assert(type(rule.synthesize)=="function","invalid synthesis callback")
        return {synthesize=rule.synthesize,effects=effects}
    end
    local result=copy_pattern(rule.result,1)
    local inputs,names={},{}
    for key,p in pairs(rule.inputs or {}) do
        assert(valid_name(key),"invalid signature field name")
        local mode="one"
        if type(p)=="table" and (p.each~=nil or p.optional~=nil) then
            assert(not (p.each~=nil and p.optional~=nil),"ambiguous field type pattern")
            mode=p.each~=nil and "each" or "optional"
            p=p.each or p.optional
        end
        inputs[key]={mode=mode,pattern=copy_pattern(p,1)}
        names[#names+1]=key
    end
    table.sort(names)
    return {effects=effects,synthesize=function(node,ctx)
        local bindings={}
        for _,name in ipairs(names) do
            local spec=inputs[name]
            local item=asdl.get(node,name)
            if spec.mode=="each" then
                assert(type(item)=="table","expected sequence field: "..name)
                for _,child in ipairs(item) do unify(spec.pattern,ctx.type_of(child),bindings) end
            elseif spec.mode~="optional" or item~=nil then
                unify(spec.pattern,ctx.type_of(item),bindings)
            end
        end
        return instantiate(result,bindings,ctx)
    end}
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
        assert(valid_name(name) and name~="_","invalid semantic type constructor")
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
            assert(type(tag)=="string","invalid semantic rule tag")
            group[tag]=compile_rule(fn)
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
    local facts, ordered, active, effects={}, {}, {}, {}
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
        local inherited={}
        for _,child in ipairs(asdl.children(node)) do
            visit(child,depth+1)
            for e in pairs(effects[child]) do inherited[e]=true end
        end
        local ty,tag=asdl.type(node),asdl.tag(node) or "@product"
        local rule=d.rules[ty] and d.rules[ty][tag]
        assert(rule,"missing semantic type rule for "..ty.."."..tag)
        local t=rule.synthesize(node,ctx)
        for _,e in ipairs(rule.effects) do inherited[e]=true end
        effects[node]=inherited
        for_model(d,t)
        active[node]=nil;facts[node]=t
        ordered[#ordered+1]=node
        return t
    end
    visit(root,1)
    local result=setmetatable({},result_mt)
    result_data[result]={model=self,root=root,facts=facts,order=ordered,effects=effects}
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
        out[i]={node=node,type=d.facts[node],effects=result_methods.effects(self,node)}
    end
    return out
end
function result_methods:root_type()
    local d=checked(self)
    return d.facts[d.root]
end

-- Inferred effects are conservative unions; an omitted declaration means
-- unknown, never pure. Returned lists are defensive copies.
function result_methods:effects(node)
    local d=checked(self)
    local out={}
    for e in pairs(assert(d.effects[node or d.root],"node not reachable in this checked tree")) do out[#out+1]=e end
    table.sort(out)
    return out
end
function result_methods:pure(node)
    return #result_methods.effects(self,node)==0
end
function result_methods:model()
    return checked(self).model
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
    assert(table.concat(result_methods.effects(before),",")==table.concat(result_methods.effects(after),","),
           "typed transform changed declared effects")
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

-- A canonical first-order term representation of a checked ASDL tree.
-- Every structural node carries independently checked semantic type spelling.
-- Arbitrary bytes in scalar strings are hexadecimal, not source syntax.
local function atom(x)
    assert(type(x)=="string" and #x>0 and not x:find("[^!-~]"),"invalid AST wire atom")
    for _,c in ipairs({"(",")","\"","'",";","\\"}) do
        assert(not x:find(c,1,true),"invalid AST wire atom")
    end
    return x
end
local function hex(s)
    return "x"..s:gsub(".",function(c)return string.format("%02x",c:byte())end)
end
local function unhex(s)
    assert(type(s)=="string" and s:match("^x[0-9a-f]*$") and #s%2==1,"invalid hexadecimal AST scalar")
    return (s:sub(2):gsub("..",function(c)return string.char(tonumber(c,16))end))
end
local function emit_value(v,encode)
    if asdl.isnode(v) then return encode(v) end
    if v==nil then return "(nil)" end
    if type(v)=="boolean" then return "(bool "..tostring(v)..")" end
    if type(v)=="number" then
        if math.type(v)=="integer" then return "(int "..tostring(v)..")" end
        return "(real "..hex(string.pack(">d",v))..")"
    end
    if type(v)=="string" then return "(string "..hex(v)..")" end
    if type(v)=="table" then
        local args={"seq"}
        local bytes=5
        for _,x in ipairs(v) do
            local piece=emit_value(x,encode)
            bytes=bytes+#piece+1;assert(bytes<=8*1024*1024,"AST wire byte limit")
            args[#args+1]=piece
        end
        return "("..table.concat(args," ")..")"
    end
    error("unsupported AST scalar")
end
local function encode_checked(before)
    local d=checked(before)
    local original,cache={},{}
    local function encode(n)
        if cache[n] then return cache[n] end
        local fields={"node",atom(asdl.type(n)),atom(asdl.tag(n) or "@product"),atom(LIB.Spelling(before:type_of(n)))}
        local bytes=2
        for _,piece in ipairs(fields) do bytes=bytes+#piece+1 end
        for _,f in ipairs(asdl.fields(n)) do
            local piece="(field "..atom(f.name).." "..emit_value(f.value,encode)..")"
            bytes=bytes+#piece+1;assert(bytes<=8*1024*1024,"AST wire byte limit")
            fields[#fields+1]=piece
        end
        local result="("..table.concat(fields," ")..")"
        assert(#result<=8*1024*1024,"AST wire byte limit")
        cache[n]=result
        -- Do not accidentally merge locations of structurally equal but
        -- distinct source nodes. Ambiguous terms are reconstructed.
        if original[result]==nil then original[result]=n
        elseif original[result]~=n then original[result]=false end
        return result
    end
    return encode(d.root),original
end
function LIB.Encode(before)
    local s=encode_checked(before)
    return s
end

-- Native providers return a canonical sfsexp-validated expression. Decode
-- only the AST wire vocabulary, then run schema and semantic validation.
local function decode(before,wire,original)
    local old=checked(before)
    local root=old.root
    local i=1
    local function parse_term(depth)
        assert(depth<=256,"AST wire depth limit")
        while wire:sub(i,i)==" " do i=i+1 end
        local c=wire:sub(i,i)
        if c=="(" then
            local start=i
            i=i+1
            local result={}
            while true do
                while wire:sub(i,i)==" " do i=i+1 end
                assert(i<=#wire,"incomplete AST wire")
                if wire:sub(i,i)==")" then i=i+1;result.wire=wire:sub(start,i-1);return result end
                result[#result+1]=parse_term(depth+1)
            end
        end
        local j=i
        while j<=#wire and not wire:sub(j,j):find("[%s()]") do j=j+1 end
        assert(j>i,"invalid AST wire atom")
        local t=atom(wire:sub(i,j-1));i=j;return t
    end
    local tree=parse_term(1)
    assert(i==#wire+1,"trailing AST wire")
    local declared,origins={},asdl.lib.require("std.sourcemap").New()
    local record=asdl.lib.require("std.sourcemap").Record
    local function value(t,fallback)
        assert(type(t)=="table" and type(t[1])=="string","invalid AST wire value")
        local op=t[1]
        if op=="node" then
            assert(#t>=4 and type(t[2])=="string" and type(t[3])=="string" and type(t[4])=="string","invalid AST wire node")
            if original[t.wire] then return original[t.wire] end
            local fields,seen={},{}
            for k=5,#t do
                local f=t[k]
                assert(type(f)=="table" and #f==3 and f[1]=="field" and type(f[2])=="string" and not seen[f[2]],"invalid or duplicate AST wire field")
                seen[f[2]]=true
                local child_origin=fallback
                if asdl.type(fallback)==t[2] and (asdl.tag(fallback) or "@product")==t[3] then
                    local ok,child=pcall(asdl.get,fallback,f[2])
                    if ok and asdl.isnode(child) then child_origin=child end
                end
                fields[f[2]]=value(f[3],child_origin)
            end
            local tag=t[3]~="@product" and t[3] or nil
            local n=asdl.make(t[2],tag,fields,fallback)
            local actual=asdl.fields(n)
            assert(#actual==#t-4,"AST wire must list every schema field")
            for k,f in ipairs(actual) do assert(t[k+4][2]==f.name,"AST wire fields must follow schema order") end
            declared[n]=t[4]
            record(origins,n,fallback)
            return n
        elseif op=="seq" then
            local r={}
            for k=2,#t do local v=value(t[k],fallback);assert(v~=nil,"nil sequence item");r[k-1]=v end
            return r
        elseif op=="nil" then assert(#t==1,"invalid nil value");return nil
        end
        assert(#t==2 and type(t[2])=="string","invalid AST wire scalar")
        if op=="int" then
            local n=tonumber(t[2]);assert(math.type(n)=="integer" and tostring(n)==t[2],"invalid integer scalar");return n
        elseif op=="bool" then assert(t[2]=="true" or t[2]=="false","invalid boolean scalar");return t[2]=="true"
        elseif op=="string" then return unhex(t[2])
        elseif op=="real" then
            local raw=unhex(t[2]);assert(#raw==8,"invalid real scalar")
            local n=string.unpack(">d",raw);assert(n==n and math.abs(n)<math.huge,"invalid finite real scalar");return n
        end
        error("unknown AST wire constructor: "..op)
    end
    local replacement=value(tree,root)
    local after=LIB.Transform(before,function()return replacement end)
    for n,expected in pairs(declared) do
        assert(LIB.Spelling(after:type_of(n))==expected,"rewrite forged semantic type annotation")
    end
    if replacement~=root and not origins[replacement] then record(origins,replacement,root) end
    return after,origins
end
-- A pass is transactional, with structural, semantic and effects checks.
-- E-graph equations must be supplied by a trusted language implementation;
-- pure declarations are required but are not an equivalence proof.
function LIB.Apply(before,provider,source,options)
    checked(before)
    options=options or {}
    assert(type(source)=="string","rewrite source must be a string")
    if provider=="egraph" then assert(before:pure(),"e-graph rewriting requires an explicitly pure typed AST") end
    assert(type(asdl.rewrite_term)=="function","native rewrite providers were not built")
    local input,original=encode_checked(before)
    local output=asdl.rewrite_term(provider,input,source,options.language,options.limits)
    if output==input then return before,asdl.lib.require("std.sourcemap").New() end
    return decode(before,output,original)
end
function LIB.Script(before,language,source,limits)
    return LIB.Apply(before,"script",source,{language=language,limits=limits})
end
function LIB.Pipeline(before,passes)
    local current=before
    local S=asdl.lib.require("std.sourcemap")
    local origins=S.New()
    assert(type(passes)=="table" and #passes<=128,"invalid typed rewrite pipeline")
    for _,p in ipairs(passes) do
        local next_result,map=LIB.Apply(current,p.provider,p.source,p)
        origins=S.Compose(origins,map)
        current=next_result
    end
    return current,origins
end

asdl.signlib(LIB)
return LIB
