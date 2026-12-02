-- Wetstone sparse constant propagation; the Lua callbacks are illustrative.
-- {!dynamo.facet#analysis:(threeaddr)}
-- {!dynamo.binds#wetstone:(dataflow-analysis)}
-- {!dynamo.contract#facts:(constants.schema.json)}

local profile = {
    facet = "analysis",
    ir = "threeaddr",
    form = "linear",
    domain = "constant",
    direction = "forward",
    solver = "sparse-worklist",

    transfer = function(op, env)
        if op.name == "const" then
            return { [op.dst] = { kind = "constant", value = op.imm } }
        end
        if op.name == "add" or op.name == "mul" then
            local a, b = env[op.a], env[op.b]
            if a and b and a.kind == "constant" and b.kind == "constant" then
                local v = (op.name == "add") and (a.value + b.value) or (a.value * b.value)
                return { [op.dst] = { kind = "constant", value = v } }
            end
        end
        return { [op.dst or "?"] = { kind = "top" } }
    end,

    join = function(a, b)
        if a.kind == "constant" and b.kind == "constant" and a.value == b.value then
            return a
        end
        return { kind = "top" }
    end,
}

return profile
