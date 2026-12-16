-- Illustrative Dynamo adapter: mortarstone/Cephyr -> control_plane.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#control_plane:(cornerstone_Cephyr)}
{!dynamo_trust#checked:()}
-- Purpose: hand a generated IR to a C11 compiler driver as a consumer.

local adapter
adapter = {
    pebble   = "mortarstone/Cephyr",
    facet    = "control_plane",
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
