-- Illustrative Dynamo adapter: third_party/tomlc99 -> control_plane.
-- Status: sketch. It translates contracts; it does not reimplement the Pebble.
{!dynamo_adapter#control_plane:(third_party_tomlc99)}
{!dynamo_trust#checked:()}
-- Purpose: parse Dynamo.toml and hand the project record to the driver.

local adapter
adapter = {
    pebble   = "third_party/tomlc99",
    facet    = "control_plane",
    contract = "dynamo.project.v1",
    trust    = "checked",

    -- Planned entry points; a driver supplies the real implementations.
    ingest   = function(contract) return contract end,
    dispatch = function(ir, contract)
        return { status = "planned", pebble = adapter.pebble, facet = adapter.facet }
    end,
    emit     = function(result) return result end,
}

return adapter
