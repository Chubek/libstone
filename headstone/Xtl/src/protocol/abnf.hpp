#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace xtl::protocol {
struct Capture {
    std::string rule;
    std::size_t offset, length;
};
struct Match {
    bool matched = false;
    std::size_t consumed = 0;
    std::vector<Capture> captures;
};

// An immutable RFC 5234 / RFC 7405 byte grammar. Parsing uses an Earley
// chart, including ambiguous alternatives, nullable and recursive rules.
class Abnf {
public:
    Abnf(std::string_view grammar, std::string_view start);
    Match parse(std::string_view bytes, bool prefix) const;
private:
    struct Grammar;
    std::shared_ptr<const Grammar> grammar_;
};
}
