local producer = coroutine.create(function(first)
    local next_value = coroutine.yield(first * 2)
    return next_value * 3, "done"
end)

local ok, partial = coroutine.resume(producer, 7)
assert(ok and partial == 14 and coroutine.status(producer) == "suspended")
local finished, total, status = coroutine.resume(producer, 14)
assert(finished and total == 42 and status == "done")
assert(coroutine.status(producer) == "dead")
return total
