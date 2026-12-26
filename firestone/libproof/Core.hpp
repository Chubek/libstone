#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <iterator>
#include <new>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace Firestone::proof {
enum class Status { Checked, AxiomDependent, Counterexample, Unknown, Incomplete, ResourceLimit, Error };
struct Limits {
    std::size_t steps = 2000000, nodes = 20000, bytes = 16 * 1024 * 1024;
    std::size_t depth = 128, bits = 4096, assignments = 65536;
};
class Error : public std::runtime_error {
    Status status_;
public:
    explicit Error(std::string message, Status status = Status::Error)
        : std::runtime_error(std::move(message)), status_(status) {}
    Status status() const noexcept { return status_; }
};
inline void require(bool condition, const char* message) {
    if (!condition) throw Error(message);
}
inline void bounded(bool condition, const char* message) {
    if (!condition) throw Error(message, Status::ResourceLimit);
}
class Budget {
    Limits limits_;
    std::size_t remaining_;
public:
    explicit Budget(Limits limits = {}) : limits_(limits), remaining_(limits.steps) {}
    const Limits& limits() const noexcept { return limits_; }
    void tick(std::size_t amount = 1) {
        bounded(amount <= remaining_, "proof step budget exhausted");
        remaining_ -= amount;
    }
    void depth(std::size_t n) const { bounded(n <= limits_.depth, "proof depth limit"); }
    std::size_t used() const noexcept { return limits_.steps - remaining_; }
};
inline constexpr std::size_t structural_limit = 65536, structural_depth = 192;
inline void check_name(const std::string& name) {
    require(!name.empty() && name.size() <= 256, "invalid symbol length");
    for (unsigned char c : name) {
        require((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '.' || c == ':' ||
                c == '$' || c == '-', "invalid symbol character");
    }
}
inline void field(std::string& out, const std::string& value) {
    out += std::to_string(value.size()) + ":" + value;
}
}
