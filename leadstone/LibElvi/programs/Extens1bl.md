# Extens1bl programs

LibElvi can run `.ccamr` (CCAMR Lua), `.lazuli` (Lazuli Ruby), and `.xtl` (Xtl Tcl)
programs when the corresponding Extens1bl backends are available. Their runtime
names are `ccamr`, `lazuli`, and `xtl`. The `hello-*` examples respond at
`/hello-ccamr`, `/hello-lazuli`, and `/hello-xtl`; add `?name=Alice` to change the
greeting. `.lua` files continue to use the Lua runtime.

Extens1bl evaluates the whole file per request in a fresh session. Programs
produce the response through host calls: `extens1bl("http.respond", 200, "OK")`
for CCAMR or Lazuli, and `extens1bl http.respond 200 OK` for Xtl.

| Host function | Arguments | Result |
|---|---|---|
| `http.request_method`, `http.request_path`, `http.request_body`, `http.request_remote_addr` | none | string |
| `http.request_remote_port` | none | integer |
| `http.request_header`, `http.request_query`, `http.request_param` | string name | string, or empty string if missing |
| `http.response_header` | string name, string value | true |
| `http.respond` | integer status (200–599), string body | true |

Header names are case-insensitive. Response headers default to
`Content-Type: text/plain; charset=utf-8` and may be changed with
`http.response_header`. Transport-managed headers cannot be set by scripts.
Call `http.respond` exactly once and finish normally with a scalar result or
no result. A failed evaluation discards any response prepared by the script.

Source and body strings are limited to 1 MiB. Per request, host calls are
limited to 128, request strings transferred to the interpreter to 1 MiB total,
and response headers written to 16 KiB total. These limits apply at the host
interface. Extens1bl executes trusted local programs and is not a sandbox.
