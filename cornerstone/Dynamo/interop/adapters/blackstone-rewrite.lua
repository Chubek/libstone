-- Illustrative Dynamo adapter: blackstone -> rewrite.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
-- {!dynamo.adapter#rewrite:(blackstone)}
-- {!dynamo.trust#checked:()}
-- Purpose: load a named kernel with its requires/preserves contract.

local adapter = {
    pebble   = "blackstone",
    facet    = "rewrite",
    contract = "dynamo.kernel.v1",
    trust    = "checked",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
