#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
namespace archlld {
struct Edge {std::string from,to,relation;};
struct DependencyGraph {
    std::vector<std::string> vertices;
    std::vector<Edge> edges;
    void vertex(std::string);
    void edge(std::string,std::string,std::string);
    std::vector<std::string> affected(std::string_view) const;
    std::vector<std::vector<std::string>> components() const;
    std::string dot() const;
    std::vector<std::uint8_t> gbin() const;
};
}
