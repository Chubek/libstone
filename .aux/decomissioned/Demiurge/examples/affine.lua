local d = require("ldemiurge")

d.libraries.register("Calibration", {
    "import Math",
    d.operator("offset", {"Int","Int"}, "Int", "a0 + a1"),
    d.ccamr("magnitude", {"Int"}, "Int", "math.abs(a0)")
})

-- synth NAME affine INPUT X1 Y1 X2 Y2 ...
-- Find the smallest absolute integer slope satisfying every observation.
d.synthesis.register("affine", function(ctx)
    local args = ctx.args
    assert(#args >= 5 and #args % 2 == 1, "expected input and at least two pairs")
    local function fit(m)
        local b = tonumber(args[3]) - m * tonumber(args[2])
        for i = 4, #args, 2 do
            if m * tonumber(args[i]) + b ~= tonumber(args[i+1]) then return nil end
        end
        return b
    end
    for step = 0, ctx.budget-1 do
        local m = (step+1)//2
        if step%2 == 0 then m = -m end
        local b = fit(m)
        if b then
            local temp = ctx.name .. "_scaled"
            local graph = d.fragment()
            graph:let(temp, "mul", args[1], tostring(m))
            graph:let(ctx.name, "offset", temp, tostring(b))
            return graph
        end
    end
    error("affine search exhausted")
end)

d.backends.register("listing", function(ir)
    local lines = {"program " .. ir.name}
    for _,n in ipairs(ir.code) do
        table.insert(lines, "v" .. n.slot .. " = " .. (n.op or n.kind) .. " -> " .. n.type)
    end
    return table.concat(lines,"\n") .. "\n"
end)
