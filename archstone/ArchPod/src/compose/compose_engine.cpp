#include "compose/compose_engine.hpp"
#include "compose/dependency_graph.hpp"
#include "util/logging.hpp"
#include <stdexcept>

namespace dompod {
namespace compose {

ComposeEngine::ComposeEngine(const ComposeFile &file)
    : file_(file), project_name_("dompod") {}

int ComposeEngine::up() {
    auto logger = util::get_logger("compose");
    logger->info("Starting compose project");
    resolve_dependencies();
    for (const auto &[name, svc] : file_.services) {
        logger->info("Starting service: {}", name);
    }
    return 0;
}

int ComposeEngine::down() {
    auto logger = util::get_logger("compose");
    logger->info("Stopping compose project");
    return 0;
}

int ComposeEngine::ps() {
    auto logger = util::get_logger("compose");
    logger->info("Listing compose services");
    return 0;
}

int ComposeEngine::logs(const std::vector<std::string> &services) {
    auto logger = util::get_logger("compose");
    logger->info("Showing compose logs");
    return 0;
}

void ComposeEngine::resolve_dependencies() {
    DependencyGraph graph;
    for (const auto &[name, svc] : file_.services) {
        graph.add_node(name);
        for (const auto &dep : svc.depends_on) {
            graph.add_edge(dep, name);
        }
    }
    if (graph.topological_sort().empty() && !file_.services.empty())
        throw std::runtime_error("compose dependency cycle");
}

void ComposeEngine::create_network(const std::string &name) {
    (void)name;
}

void ComposeEngine::create_volume(const std::string &name) {
    (void)name;
}

} // namespace compose
} // namespace dompod
