#pragma once

#include <cephyr/diagnostics.hpp>
#include <cephyr/hir/HIR.hpp>

#include <string>
#include <vector>

namespace cephyr::hir {

struct VerifyOptions {
    bool allow_unreachable = true; // Report as a warning when true.
    bool require_declarations = false;
};

struct FunctionShape {
    std::vector<std::vector<unsigned>> predecessors;
    std::vector<std::vector<unsigned>> successors;
    std::vector<std::vector<std::uint64_t>> dominators;
    std::vector<unsigned> definition_block; // Value ID -> defining block, or UINT_MAX.
    std::vector<unsigned> definition_index;  // Position within block, or UINT_MAX.
    std::vector<bool> definition_is_block_param;
    std::vector<bool> reachable;
};

// Verify one function. Diagnostics are emitted through Cephyr's collector with
// stable hir.verify.* codes. The returned shape is filled even on failure so
// analyses can inspect the valid prefix.
[[nodiscard]] FunctionShape verify_function(const Function &function, cephyr::Diagnostics &diagnostics,
                                            const std::string &file, const Module *module = nullptr);

// Verify declarations, unique names and every function.
[[nodiscard]] bool verify_module(const Module &module, cephyr::Diagnostics &diagnostics,
                                 const std::string &file,
                                 VerifyOptions options = {});

[[nodiscard]] bool block_dominates(const FunctionShape &shape, unsigned definition_block,
                                   unsigned use_block);

} // namespace cephyr::hir
