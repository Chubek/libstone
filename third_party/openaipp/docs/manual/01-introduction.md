# Chapter 1: Introduction to OpenAIpp

OpenAIpp 0.2 is a header-only C++20 client. Use `openapipp::low` when you want to pass JSON text or multipart data directly, `openapipp::high` when you want typed requests and responses, and the optional `openapipp::dsl` when you want to compose reusable request stages. The low layer returns raw response bodies. Its generated registry covers the vendored specification, but the registry and the set of callable wrappers are not the same thing.

## Quick Start

```cpp
#include <OpenAIpp.hpp>
#include <iostream>

int main() {
  auto client = openapipp::high::Client::from_env();
  for (const auto& model : client.models().list().data) {
    std::cout << model.id.value() << '\n';
  }
}
```

This call needs API credentials. The CMake tests use an injected transport or a loopback server and do not need credentials.

## Installation

From the repository root:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix /path/to/prefix
```

In another CMake project, use `find_package(openaipp 0.2 CONFIG REQUIRED)` and link to `openaipp::openaipp`. The headers from cpp-httplib, nlohmann-json and, when enabled, DSLtk are installed with the library. HTTPS requires OpenSSL. `<OpenAI.hpp>` forwards to `<OpenAIpp.hpp>`; the old include path does not imply that every 0.1 endpoint wrapper is unchanged.

## Configuration

`high::Client::from_env()` reads `OPENAI_API_KEY`, `OPENAI_ORG_ID`, `OPENAI_PROJECT_ID` and `OPENAI_USER_AGENT`. Set `OPENAI_BASE_URL` to override `https://api.openai.com/v1`; `OPENAI_BASE` is a fallback. A locally constructed `core::ClientConfig` does not read the environment.

The next chapter covers Chat Completions.
