-- routes.lua — Example showing route-parameter access
function handle(request)
    return {
        status = 200,
        headers = {["Content-Type"] = "text/html"},
        body = "<!DOCTYPE html>\n<html>\n<head><title>DomHTTP</title></head>\n"
            .. "<body>\n"
            .. "<h1>Welcome to DomHTTP</h1>\n"
            .. "<p>You requested: <code>" .. request.method .. " " .. request.path .. "</code></p>\n"
            .. "<p>Remote: " .. request.remote_addr .. "</p>\n"
            .. "</body>\n</html>"
    }
end
