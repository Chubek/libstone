-- Illustrative binary-analysis facet over a lifted register VM.
{!dynamo_facet#analysis:(regvm)}
{!dynamo_binds#wetstone:(symbolic_exec,pointer_analysis)}
{!dynamo_binds#yellowstone:(qbfd,qdwarf)}
{!dynamo_contract#facts:(lifted_facts_schema_json)}

local profile = {
    facet = "analysis",
    ir = "regvm",
    form = "register_vm",
    domain = "path_constraints",

    recover = {
        "direct_branch_targets",
        "call_return_patterns",
        "stack_accesses",
    },

    transfer = function(op, env)
        if op.name == "load" then
            return { reads_memory = true, may_trap = true }
        end
        if op.name == "branch" then
            return { control_dependency = true, targets = env[op.target] }
        end
        return { reads_memory = false }
    end,

    limits = { path_depth = 64, budget = 100000 },
}

return profile
