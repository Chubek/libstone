# OpenAIpp

OpenAIpp 0.2 is a header-only C++20 client. Use `openapipp::low` for raw endpoint calls, `openapipp::high` for typed requests and responses, or the optional `openapipp::dsl` for request pipelines. The generated registry describes the vendored OpenAPI document; not every operation has a dedicated wrapper.

```cpp
#include <OpenAIpp.hpp>
#include <iostream>

int main() {
  auto client = openapipp::high::Client::from_env();
  openapipp::high::ResponseRequest request;
  request.model = "gpt-4.1"; // Choose a model available to your project.
  request.input = std::string("Explain RAII in one sentence.");
  std::cout << client.responses().create(request).output_text() << '\n';
}
```

Set `OPENAI_API_KEY` before running the example. `OPENAI_BASE_URL` defaults to `https://api.openai.com/v1`. The offline tests require no credentials and use only mock transports and a loopback server.

```sh
cmake -S . -B build -DOPENAIPP_BUILD_EXAMPLES=ON
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix /path/to/prefix
```

In a consumer project, point `CMAKE_PREFIX_PATH` at that prefix:

```cmake
find_package(openaipp 0.2 CONFIG REQUIRED)
target_link_libraries(my_target PRIVATE openaipp::openaipp)
```

OpenSSL (HTTPS) and DSLtk are enabled by default. To disable one, set `OPENAIPP_ENABLE_OPENSSL=OFF` or `OPENAIPP_ENABLE_DSL=OFF`. Without OpenSSL, use local HTTP or an injected transport. `OPENAIPP_BUILD_TESTS` defaults to ON for a standalone build, and `OPENAIPP_SANITIZE` enables ASan and UBSan for the tests with GCC or Clang.

See the [manual](docs/FrontPage.md) and [vendored-spec notes](docs/openapi-revision.md).
`<OpenAI.hpp>` remains a forwarding header; see the manual for changes to individual calls.

[MIT license](LICENSE).
