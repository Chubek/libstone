-- Illustrative graphical SSA control plane.
{!dynamo_ir#graphical:(gssa)}
{!dynamo_binds#firestone:(libir_SimpleSSAGraph_hpp)}

local typing = require("typing")

local Node = typing.NewTerm("GSSA.Node", function(v)
    return type(v) == "table" and v.id ~= nil and v.kind ~= nil
end)
local Edge = typing.NewTerm("GSSA.Edge", function(v)
    return type(v) == "table" and v.from ~= nil and v.to ~= nil
end)

local ir = {
    name = "gssa",
    kind = "graphical",
    node = Node,
    edge = Edge,
    kinds = { "value", "phi", "branch", "return" },
    invariants = {
        "single_assignment",
        "dominance",
        "type_consistency",
        "valid_control_flow",
    },
    effects = { "pure", "reads_memory", "writes_memory", "may_trap" },
}

return ir
