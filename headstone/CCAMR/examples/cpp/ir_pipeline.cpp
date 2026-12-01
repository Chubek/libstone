#include <ccamr/ccamr.hpp>

#include <cstdint>
#include <iostream>
#include <variant>

int main() {
    const auto chunk = ccamr::parse("local n = 0; for i = 1, 6 do n = n + i end; return n * 2");
    const auto module = ccamr::ir::lower(chunk);
    const auto bytes = ccamr::ir::serialize(module);
    const auto decoded = ccamr::ir::deserialize(bytes);
    if (!decoded.ok()) {
        std::cerr << decoded.errors.front().message << '\n';
        return 1;
    }

    const auto program = ccamr::compile_module(decoded.module);
    const auto reference = ccamr::VM{}.execute(program);
    const auto generated = ccamr::vmweave::run_tape(program);
    const auto expected = std::get<std::int64_t>(reference.storage());
    if (expected != std::get<std::int64_t>(generated.storage())) return 1;
    std::cout << bytes.size() << " IR bytes; both VM dispatch paths returned " << expected << '\n';
}
