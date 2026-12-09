#pragma once

#include <cephyr/lower.hpp>
#include "limestone/wasmutils/WASM-Module.hpp"

namespace cephyr::detail {

std::optional<std::string> lower_wasm(Node *, const Preprocessed &, Diagnostics &, bool wat);

class WasmBackend {
public:
    bool add(const Function &function);
    std::optional<std::string> finish(Diagnostics &diag, const std::string &file, bool wat);
private:
    struct Call {
        std::uint32_t function;
        std::size_t instruction;
        std::string name;
        Location where;
    };
    limestone::wasmutils::core::Module module_;
    std::map<std::string, std::uint32_t, std::less<>> indices_;
    std::vector<Call> calls_;
    std::size_t instruction_count_ = 0;
};

} // namespace cephyr::detail
