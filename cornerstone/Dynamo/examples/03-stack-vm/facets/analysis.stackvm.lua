-- Illustrative analysis facet: stack-effect and type verification.
{!dynamo_facet#analysis:(stackvm)}
{!dynamo_binds#limestone:(vmweave,checked_abstract_stack_semantics)}
{!dynamo_contract#facts:(stack_effects_schema_json)}

local profile = {
    facet = "analysis",
    ir = "stackvm",
    form = "stack_vm",
    domain = "stack_effect",

    transfer = function(inst, depth, types)
        local e = inst.effect
        if depth < e.pop then
            return { error = "stack underflow" }
        end
        if e.pop == 2 and (types[#types] ~= "i32" or types[#types - 1] ~= "i32") then
            return { error = "operand type mismatch" }
        end
        return { depth = depth - e.pop + e.push, types = { "i32" } }
    end,

    invariant = "depth >= 0 and types are consistent at every instruction",
}

return profile
