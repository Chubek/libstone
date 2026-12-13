-- Illustrative Dynamo adapter: novostone -> proof.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#proof:(novostone)}
{!dynamo_trust#verified:()}
-- Purpose: package a rewrite artifact as a replayable proof-carrying certificate.

local adapter
adapter = {
    pebble   = "novostone",
    facet    = "proof",
    contract = "dynamo.certificate.v1",
    trust    = "verified",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
