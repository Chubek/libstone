local channel = csp.channel() -- Unbuffered: send and receive rendezvous.
local idle = csp.channel(1)

local results = csp.run(function()
    local producer = csp.spawn(function()
        assert(csp.send(channel, 20))
        assert(csp.send(channel, 22))
        assert(csp.close(channel))
        return "finished"
    end)

    local chosen, first, received = csp.poll({
        {channel = idle},
        {channel = channel},
    })
    assert(chosen == 2 and received and first == 20)
    local second, ok = csp.recv(channel)
    assert(ok and second == 22)

    local _, still_open = csp.recv(channel)
    assert(not still_open)
    local joined = csp.join(producer)
    assert(joined == "finished")
    return first + second
end)

assert(results[1].ok and results[1][1] == 42)
return results[1][1]
