-- hello.lua — Example DomHTTP Lua program
function handle(request)
    local name = request.query["name"] or "World"

    return {
        status = 200,
        headers = {["Content-Type"] = "application/json"},
        body = json.encode({
            message = "Hello from DomHTTP Lua!",
            greeting = "Hello, " .. name .. "!",
            method = request.method,
            path = request.path
        })
    }
end
