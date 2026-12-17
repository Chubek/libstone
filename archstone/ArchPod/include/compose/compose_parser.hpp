#ifndef DOMPOD_COMPOSE_COMPOSE_PARSER_HPP
#define DOMPOD_COMPOSE_COMPOSE_PARSER_HPP

#include <string>
#include <vector>
#include <map>
#include <nlohmann/json_fwd.hpp>

namespace dompod {
namespace compose {

struct ComposeService {
    std::string name;
    std::string image;
    std::string container_name;
    std::vector<std::string> command;
    std::vector<std::string> ports;
    std::vector<std::string> volumes;
    std::vector<std::string> environment;
    std::vector<std::string> depends_on;
    std::map<std::string, std::string> labels;
    bool privileged = false;
};

struct ComposeFile {
    std::string version;
    std::map<std::string, ComposeService> services;
    std::map<std::string, std::string> networks;
    std::map<std::string, std::string> volumes;
};

class ComposeParser {
public:
    ComposeFile parse_file(const std::string &path);
    ComposeFile parse_string(const std::string &yaml);
};

} // namespace compose
} // namespace dompod

#endif
