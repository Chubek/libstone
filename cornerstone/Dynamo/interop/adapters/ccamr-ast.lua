-- Illustrative Dynamo adapter: headstone/CCAMR -> control_plane.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
-- {!dynamo.adapter#control_plane:(headstone/CCAMR)}
-- {!dynamo.trust#checked:()}
-- Purpose: serialise a facet script's AST and recover its directives and type terms.

local adapter = {
    pebble   = "headstone/CCAMR",
    facet    = "control_plane",
    contract = "dynamo.ast.v1",
    trust    = "checked",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
