local d = require("ldemiurge")
d.backends.register("inventory", function(ir)
    local result = {}
    for _, f in ipairs(ir.functions) do
        table.insert(result, f.name .. ":" .. f["return"])
    end
    for _, c in ipairs(ir.classes) do
        for _, f in ipairs(c.methods) do
            table.insert(result, c.name .. "." .. f.name .. ":" .. f["return"])
        end
    end
    return table.concat(result, "\n") .. "\n"
end)
