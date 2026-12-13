-- Illustrative Dynamo adapter: third_party/openaipp -> synthesis.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#synthesis:(third_party_openaipp)}
{!dynamo_trust#external:()}
-- Purpose: accept a proposed contract as untrusted data with llm provenance.

local adapter
adapter = {
    pebble   = "third_party/openaipp",
    facet    = "synthesis",
    contract = "dynamo.contract.v1",
    trust    = "external",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
