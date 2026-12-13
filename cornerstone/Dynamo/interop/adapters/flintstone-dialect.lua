-- Illustrative Dynamo adapter: flintstone -> control_plane.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#control_plane:(flintstone)}
{!dynamo_trust#verified:()}
-- Purpose: bind an IR kind to a parametric dialect and its verified lowering.

local adapter
adapter = {
    pebble   = "flintstone",
    facet    = "control_plane",
    contract = "dynamo.dialect.v1",
    trust    = "verified",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
