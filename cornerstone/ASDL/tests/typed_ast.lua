local T=asdl.lib.require("std.typed_ast")
local M=T.Model{types={integer=0,boolean=0,pair=2},rules={expr={
    Number=function(_,c) return c.type("integer") end,
    Flag=function(_,c) return c.type("boolean") end,
    Add=function(n,c)
        local a=c.type_of(asdl.get(n,"left"))
        c.require_same(a,c.type("integer"))
        return c.require_same(a,c.type_of(asdl.get(n,"right")))
    end,
    Pair=function(n,c)
        return c.type("pair",c.type_of(asdl.get(n,"first")),c.type_of(asdl.get(n,"second")))
    end
}}}
local function number(v,origin) return asdl.make("expr","Number",{value=v},origin) end
local function flag(v) return asdl.make("expr","Flag",{value=v}) end
local one,two=number(1),number(2)
local root=asdl.make("expr","Add",{left=one,right=two},{begin=0,finish=3,origin=7})
local checked=M:check(root)
assert(T.Spelling(checked:root_type())=="integer")
assert(#checked:entries()==3 and checked:type_of(one)==M:type("integer"))
assert(not pcall(asdl.set,one,"value",3))
assert(not pcall(M.check,M,asdl.make("expr","Add",{left=flag(true),right=two})))
local pair=asdl.make("expr","Pair",{first=one,second=flag(true)})
assert(T.Spelling(M:check(pair):root_type())=="pair<integer,boolean>")
assert(not pcall(M.type,M,"pair",M:type("integer")))
local other=T.Model{types={integer=0},rules={}}
assert(not pcall(M.type,M,"pair",other:type("integer"),M:type("integer")))
assert(not pcall(checked.type_of,checked,pair))
local folded,origins=T.Rewrite(checked,function(n)
    if asdl.tag(n)=="Add" then
        return number(asdl.get(asdl.get(n,"left"),"value")+asdl.get(asdl.get(n,"right"),"value"),n)
    end
end)
assert(asdl.tag(folded:root())=="Number" and asdl.get(folded:root(),"value")==3)
assert(asdl.location(folded:root()).origin==7)
assert(asdl.lib.require("std.sourcemap").Trace(origins,folded:root())==root)
assert(not pcall(T.Transform,checked,function() return flag(true) end))
assert(asdl.tag(checked:root())=="Add")
print("typed ASDL checks and real ASDL rewrites passed")
