-- Illustrative Dynamo adapter: moonstone/mahak -> control_plane.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
-- {!dynamo.adapter#control_plane:(moonstone/mahak)}
-- {!dynamo.trust#checked:()}
-- Purpose: import a measured session as an opt-in cost contract.

local adapter = {
    pebble   = "moonstone/mahak",
    facet    = "control_plane",
    contract = "dynamo.cost.v1",
    trust    = "checked",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
