-- Illustrative Dynamo adapter: sandstone -> analysis.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
-- {!dynamo.adapter#analysis:(sandstone)}
-- {!dynamo.trust#checked:()}
-- Purpose: bind instruction encodings and decoder data to a control plane.

local adapter = {
    pebble   = "sandstone",
    facet    = "analysis",
    contract = "dynamo.encoding.v1",
    trust    = "checked",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
