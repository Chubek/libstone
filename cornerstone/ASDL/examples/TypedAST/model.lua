local T=asdl.lib.require("std.typed_ast")
local R=asdl.lib.require("std.rewrite").Rewrite
local model=T.Model{
    types={integer=0,boolean=0,pair=2},
    rules={expr={
        Number=function(_,c) return c.type("integer") end,
        Flag=function(_,c) return c.type("boolean") end,
        Add=function(n,c)
            local a=c.type_of(asdl.get(n,"left"))
            local b=c.type_of(asdl.get(n,"right"))
            c.require_same(a,c.type("integer"),"left of Add must be integer")
            return c.require_same(a,b,"right of Add must be integer")
        end,
        Pair=function(n,c)
            return c.type("pair",c.type_of(asdl.get(n,"first")),c.type_of(asdl.get(n,"second")))
        end
    }}
}
-- This actual ASDL rewrite folds only a checked Add of literal integer
-- operands, preserving Lua/native ASDL's signed integer representation.
local function transform(root)
    return R.bottom_up(root,function(n)
        if asdl.tag(n)~="Add" then return nil end
        local l,r=asdl.get(n,"left"),asdl.get(n,"right")
        if asdl.tag(l)=="Number" and asdl.tag(r)=="Number" then
            local a,b=asdl.get(l,"value"),asdl.get(r,"value")
            if (b>0 and a>math.maxinteger-b) or
               (b<0 and a<math.mininteger-b) then return nil end
            return asdl.make("expr","Number",{value=a+b},n)
        end
    end)
end
return {model=model,transform=transform}
