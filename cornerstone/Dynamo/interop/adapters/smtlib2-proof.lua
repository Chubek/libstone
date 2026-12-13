-- Illustrative Dynamo adapter: headstone/SMTLIB2 -> proof.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#proof:(headstone_SMTLIB2)}
{!dynamo_trust#checked:()}
-- Purpose: emit an obligation script and import a verdict with its checker.

local adapter
adapter = {
    pebble   = "headstone/SMTLIB2",
    facet    = "proof",
    contract = "dynamo.obligation.v1",
    trust    = "checked",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
