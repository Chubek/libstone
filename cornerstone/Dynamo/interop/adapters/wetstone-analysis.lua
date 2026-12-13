-- Illustrative Dynamo adapter: wetstone -> analysis.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#analysis:(wetstone)}
{!dynamo_trust#checked:()}
-- Purpose: run a declared analysis and write back facts with a completeness condition.

local adapter
adapter = {
    pebble   = "wetstone",
    facet    = "analysis",
    contract = "dynamo.facts.v1",
    trust    = "checked",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
