-- JSON battery implementation
local json = {}

function json.parse(str)
    -- Uses simdjson via FFI
    return ffi.simdjson_parse(str)
end

function json.stringify(obj)
    return ffi.simdjson_stringify(obj)
end

return json
