-- Illustrative Dynamo adapter: cornerstone/ArchVirt -> analysis.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#analysis:(cornerstone_ArchVirt)}
{!dynamo_trust#external:()}
-- Purpose: read machine profiles for ISA-level analysis.

local adapter
adapter = {
    pebble   = "cornerstone/ArchVirt",
    facet    = "analysis",
    contract = "dynamo.isa.v1",
    trust    = "external",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
