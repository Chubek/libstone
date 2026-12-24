-- HTTP battery implementation
local http = {}

function http.get(url)
    -- Uses curl via FFI
    return ffi.curl_get(url)
end

function http.post(url, data)
    return ffi.curl_post(url, data)
end

return http
