#include "compose/compose_parser.hpp"
#include "util/logging.hpp"
#include <yaml-cpp/yaml.h>
#include <fstream>

namespace dompod {
namespace compose {

ComposeFile ComposeParser::parse_file(const std::string &path) {
    auto logger = util::get_logger("compose");
    logger->info("Parsing compose file: {}", path);
    std::ifstream ifs(path);
    if (!ifs) return {};
    std::string yaml_str((std::istreambuf_iterator<char>(ifs)),
                         std::istreambuf_iterator<char>());
    return parse_string(yaml_str);
}

ComposeFile ComposeParser::parse_string(const std::string &yaml_str) {
    ComposeFile file;
    if (yaml_str.empty()) return file;
    YAML::Node root;
    try { root = YAML::Load(yaml_str); } catch (const YAML::Exception &) { return file; }
    if (!root || !root.IsMap()) return file;
    file.version = root["version"].as<std::string>("3.8");
    if (!root["services"] || !root["services"].IsMap()) return file;
    for (const auto &svc : root["services"]) {
        ComposeService s;
        s.name = svc.first.as<std::string>();
        s.image = svc.second["image"].as<std::string>("");
        s.container_name = svc.second["container_name"].as<std::string>("");
        if (svc.second["command"]) {
            if (svc.second["command"].IsSequence()) for (const auto &v : svc.second["command"]) s.command.push_back(v.as<std::string>());
            else s.command.push_back(svc.second["command"].as<std::string>());
        }
        auto read_list = [](const YAML::Node &n, std::vector<std::string> &out) {
            if (!n) return; if (n.IsSequence()) for (const auto &v : n) out.push_back(v.as<std::string>());
            else out.push_back(n.as<std::string>());
        };
        read_list(svc.second["ports"], s.ports);
        read_list(svc.second["volumes"], s.volumes);
        read_list(svc.second["environment"], s.environment);
        read_list(svc.second["depends_on"], s.depends_on);
        s.privileged = svc.second["privileged"].as<bool>(false);
        if (svc.second["labels"] && svc.second["labels"].IsMap()) {
            for (const auto &label : svc.second["labels"])
                s.labels[label.first.as<std::string>()] = label.second.as<std::string>("");
        }
        file.services[s.name] = s;
    }
    if (root["networks"]) for (const auto &n : root["networks"]) file.networks[n.first.as<std::string>()] = n.second.IsMap() ? n.second["driver"].as<std::string>("bridge") : "bridge";
    if (root["volumes"]) for (const auto &v : root["volumes"]) file.volumes[v.first.as<std::string>()] = v.second.IsMap() ? v.second["driver"].as<std::string>("local") : "local";
    return file;
}

} // namespace compose
} // namespace dompod
