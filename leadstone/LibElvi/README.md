# LibElvi / DomHTTP

LibElvi provides the `domhttp` server, an embeddable C++ HTTP framework, and an
installable SDK. The server and the SDK use the same request, response,
routing, middleware, static-file, and template code.

## Build and run

```sh
cmake -S leadstone/LibElvi -B build/libelvi -DCMAKE_BUILD_TYPE=Release
cmake --build build/libelvi -j
ctest --test-dir build/libelvi --output-on-failure
./build/libelvi/domhttp --address 127.0.0.1 --port 8080
curl http://127.0.0.1:8080/health
```

LibElvi builds on POSIX socket platforms and requires OpenSSL, spdlog, and
toml++. It uses the repository copies of
Lua, cpp-httplib, and nlohmann/json; RE2 and zstd are used when found. It can use
installed LibEvt and Extens1bl packages or build them from this checkout.
Extens1bl support is enabled by default and can be disabled with
`-DLIBELVI_WITH_EXTENS1BL=OFF`. From the Libstone root, the server can also be
enabled with `-DLIBSTONE_BUILD_LIBELVI=ON`.

Pass `--config FILE` for TOML or JSON settings, including bind address, request
size, connection timeout, static-file roots, and named programs. See
[`domhttp.toml`](domhttp.toml) for an example. Relative paths in that file are
resolved from the server's working directory.

Plain HTTP uses LibEvt to accept connections, watch socket readiness, enforce
deadlines, and run application handlers on a bounded worker pool. The native
transport accepts HTTP/1.0 and HTTP/1.1 with `Content-Length` bodies and closes
each connection after its response. Keep-alive, chunked uploads, and protocol
upgrades are not supported by this transport. Direct HTTPS still uses the
existing cpp-httplib/OpenSSL server loop. `SIGINT` and `SIGTERM` request
server shutdown from the CLI.

## C++ SDK

Install the SDK with `cmake --install build/libelvi --prefix /path/to/prefix`.
In the consuming CMake project:

```cmake
find_package(LibElvi CONFIG REQUIRED)
target_link_libraries(my_server PRIVATE LibElvi::elvi)
```

```cpp
#include <domhttp/domhttp.h>

int main() {
    domhttp::DomHTTP server;
    server.get("/hello", [](const domhttp::Request&) {
        return domhttp::Response::text("Hello from LibElvi\n");
    });
    server.listen("127.0.0.1", 8080);
}
```

Use `Router::mount` to group routes under a path prefix and `Router::around`
for middleware that can inspect or replace the downstream response.
`DomHTTP::dispatch` runs the application pipeline without opening a socket.
For an embedded listener, call `serve()` on a serving thread and `stop()` from
another thread. When binding port `0`, use `bound_port()` after startup to
discover the assigned port. Join the serving thread before destroying the
server. Register routes and programs before starting; handlers that share
mutable state must synchronize it.

## Extens1bl programs

Put `.ccamr`, `.lazuli`, and `.xtl` files in the configured programs directory
to expose trusted CCAMR (Lua), Lazuli (Ruby), and Xtl (Tcl) scripts by filename:

```sh
./build/libelvi/domhttp --address 127.0.0.1 --programs leadstone/LibElvi/programs
curl 'http://127.0.0.1:8080/hello-xtl?name=Ada'
```

Scripts run in a fresh Extens1bl session per request. The host API supplies
request data and lets scripts set a response. See
[`programs/Extens1bl.md`](programs/Extens1bl.md) for the API, examples, and
execution limits. Existing `.lua` programs continue to use the Lua runtime.
