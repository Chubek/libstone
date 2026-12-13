-- Illustrative Dynamo adapter: cornerstone/LLSynth -> synthesis.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#synthesis:(cornerstone_LLSynth)}
{!dynamo_trust#checked:()}
-- Purpose: synthesise language tooling from a facet specification.

local adapter
adapter = {
    pebble   = "cornerstone/LLSynth",
    facet    = "synthesis",
    contract = "dynamo.tool.v1",
    trust    = "checked",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
