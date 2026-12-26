#pragma once
#include "Theorem.hpp"
namespace Firestone::proof {
struct Diagnostic {
    Status status;
    std::string message;
    std::optional<std::size_t> node;
};
struct CheckResult {
    std::optional<Theorem> theorem;
    Diagnostic diagnostic;
    std::size_t steps=0;
    explicit operator bool()const noexcept{return theorem.has_value();}
};
}
