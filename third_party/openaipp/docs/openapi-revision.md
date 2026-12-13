# Vendored OpenAPI revision

- File: `third_party/openai-openapi/openapi.json`
- OpenAPI version: **3.1.0**
- API `info.version`: **2.3.0**
- Server: `https://api.openai.com/v1`
- Paths: 245
- Operations: 388
- Coverage: the vendored document is authoritative for paths, methods,
  parameters and schema names. It is not patched.

The low-level endpoint metadata in `include/OpenAIpp/Low/Generated.hpp` is
derived deterministically from this file. Regenerate and verify with:

```sh
python3 tools/generate_endpoints.py
python3 tools/generate_endpoints.py --check
tools/check_generated.sh
```

`Generated.hpp` records both the OpenAPI version and the API version. A
specification update therefore requires regenerating the header and
reviewing the resulting endpoint diff; hand edits are not supported.

Deprecated operations remain visible in the metadata (`Endpoint::deprecated`)
and legacy Assistants/Threads bindings stay isolated in
`include/OpenAIpp/Low/Assistants.hpp`.
