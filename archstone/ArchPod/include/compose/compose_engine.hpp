#ifndef DOMPOD_COMPOSE_COMPOSE_ENGINE_HPP
#define DOMPOD_COMPOSE_COMPOSE_ENGINE_HPP

#include "compose_parser.hpp"
#include <string>
#include <vector>

namespace dompod {
namespace compose {

class ComposeEngine {
public:
    explicit ComposeEngine(const ComposeFile &file);
    int up();
    int down();
    int ps();
    int logs(const std::vector<std::string> &services);

private:
    ComposeFile file_;
    std::string project_name_;
    void resolve_dependencies();
    void create_network(const std::string &name);
    void create_volume(const std::string &name);
};

} // namespace compose
} // namespace dompod

#endif
