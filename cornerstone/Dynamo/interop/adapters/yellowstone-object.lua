-- Illustrative Dynamo adapter: yellowstone -> analysis.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#analysis:(yellowstone)}
{!dynamo_trust#checked:()}
-- Purpose: read object sections, symbols and relocations as contracts.

local adapter
adapter = {
    pebble   = "yellowstone",
    facet    = "analysis",
    contract = "dynamo.object.v1",
    trust    = "checked",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
