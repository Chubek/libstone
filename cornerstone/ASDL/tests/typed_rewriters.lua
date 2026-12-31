local T=asdl.lib.require("std.typed_ast")
local model=T.Model{
    types={integer=0,boolean=0,pair=2},
    rules={expr={
        Number={result="integer",effects={}},
        Flag={result="boolean",effects={}},
        Add={result="integer",inputs={left="integer",right="integer"},effects={}},
        Pair={result={"pair","?a","?b"},inputs={first="?a",second="?b"},effects={}}
    }}
}
local function num(v) return asdl.make("expr","Number",{value=v}) end
local function add(a,b) return asdl.make("expr","Add",{left=a,right=b},{begin=1,finish=9,origin=77}) end
local x=num(42)
local root=add(x,num(0))
local before=model:check(root)
assert(before:pure() and before:root_type()==model:type("integer"))
assert(T.Encode(before)=="(node expr Add integer (field left (node expr Number integer (field value (int 42)))) (field right (node expr Number integer (field value (int 0)))))")
local pattern=[[(rules (rule (node expr Add integer (field left ?x) (field right (node expr Number integer (field value (int 0))))) ?x))]]
local program=[[(datalog (rule (replace ?a ?left) (ast ?a expr Add integer) (field ?a left ?left) (field ?a right ?right) (ast ?right expr Number integer) (field ?right value ?v) (integer ?v 0)))]]
for _,provider in ipairs({"pattern","egraph","datalog"}) do
    local after,origins=T.Apply(before,provider,provider=="datalog" and program or pattern)
    assert(after:root()==x and after:root_type()==before:root_type())
    assert(asdl.lib.require("std.sourcemap").Trace(origins,after:root())==root)
end
local replacement="(node expr Number integer (field value (int 9)))"
local after=T.Pipeline(before,{
    {provider="pattern",source=pattern},
    {provider="pattern",source="(rules (rule (node expr Number integer (field value (int 42))) "..replacement.."))"}
})
assert(asdl.get(after:root(),"value")==9)
assert(asdl.get(x,"value")==42 and asdl.tag(root)=="Add")
assert(not pcall(T.Apply,before,"pattern","(rules (rule (node expr Add integer ?a ?b) (node expr Number boolean (field value (int 7)))))"))
assert(not pcall(T.Apply,before,"pattern","(rules (rule (node expr Add integer ?a ?b) (node expr Flag boolean (field value (bool true)))))"))
assert(not pcall(T.Apply,before,"pattern","(rules (rule (node expr Add integer ?a ?b) (node expr Number integer (field bad (int 7)))))"))
local pair=asdl.make("expr","Pair",{first=x,second=asdl.make("expr","Flag",{value=false})})
assert(T.Spelling(model:check(pair):root_type())=="pair<integer,boolean>")
local impure=T.Model{types={integer=0},rules={expr={Number={result="integer",effects={"io"}}}}}
assert(not pcall(T.Apply,impure:check(x),"egraph","(rules)"))
print("typed Lua AST all declarative native providers and rejection passed")

for _,lang in ipairs({"ccamr","lazuli","xtl"}) do
    if asdl.rewrite_script_available(lang) then
        local script
        if lang=="xtl" then script="extens1bl asdl.submit {"..replacement.."}"
        elseif lang=="ccamr" then script="return extens1bl('asdl.submit','"..replacement.."')"
        else script="extens1bl('asdl.submit','"..replacement.."')" end
        local r=T.Script(before,lang,script)
        assert(asdl.get(r:root(),"value")==9)
        local bad="(node expr Number boolean (field value (int 9)))"
        if lang=="xtl" then script="extens1bl asdl.submit {"..bad.."}"
        elseif lang=="ccamr" then script="return extens1bl('asdl.submit','"..bad.."')"
        else script="extens1bl('asdl.submit','"..bad.."')" end
        assert(not pcall(T.Script,before,lang,script))
    end
end
print("all available Extens1bl typed AST scripting adapters passed")
