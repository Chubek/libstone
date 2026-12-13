-- Illustrative Dynamo adapter: weighstone -> analysis.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#analysis:(weighstone)}
{!dynamo_trust#verified:()}
-- Purpose: query exact integer, interval and dependence facts.

local adapter
adapter = {
    pebble   = "weighstone",
    facet    = "analysis",
    contract = "dynamo.facts.v1",
    trust    = "verified",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
