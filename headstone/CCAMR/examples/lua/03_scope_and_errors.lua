-- A to-be-closed variable receives the error object during unwinding.
local closed_with
local marker = {}
local ok, failure = pcall(function()
    local resource <close> = setmetatable({}, {
        __close = function(_, err)
            closed_with = err
        end,
    })
    error(marker)
end)
assert(not ok and failure == marker and closed_with == marker)

local ok2, message = xpcall(function()
    error("missing record", 0)
end, function(err)
    return "lookup failed: " .. err
end)
assert(not ok2 and message == "lookup failed: missing record")
return message
