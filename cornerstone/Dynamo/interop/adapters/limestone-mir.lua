-- Illustrative Dynamo adapter: limestone -> rewrite.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#rewrite:(limestone)}
{!dynamo_trust#checked:()}
-- Purpose: exchange machine IR and trace records with the late-stage framework.

local adapter
adapter = {
    pebble   = "limestone",
    facet    = "rewrite",
    contract = "dynamo.mir.v1",
    trust    = "checked",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
