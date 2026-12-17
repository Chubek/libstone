#include "image/parser_podfile.hpp"
#include "util/logging.hpp"
#include "util/file.hpp"
#include "util/string.hpp"
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace dompod {
namespace image {

Podfile Podfile::parse(const std::string &path) {
    auto logger = util::get_logger("image");
    logger->info("Parsing PODFILE: {}", path);
    Podfile podfile;
    podfile.syntax_version = "1.0";
    std::string content = util::read_file(path);
    std::istringstream iss(content);
    std::string line;
    PodfileStage current;
    bool have_stage = false;
    while (std::getline(iss, line)) {
        line = util::trim(line);
        if (line.empty() || line[0] == '#') continue;
        if (auto comment = line.find(" #"); comment != std::string::npos)
            line = util::trim(line.substr(0, comment));
        if (util::starts_with(line, "SYNTAX ")) { podfile.syntax_version = util::trim(line.substr(7)); continue; }
        if (util::starts_with(line, "FROM ")) {
            if (have_stage) podfile.stages.push_back(current);
            current = PodfileStage{};
            current.base_image = line.substr(5);
            auto as = current.base_image.find(" AS ");
            if (as != std::string::npos) { current.name = util::trim(current.base_image.substr(as + 4)); current.base_image = util::trim(current.base_image.substr(0, as)); }
            have_stage = true;
        } else if (!have_stage) {
            continue;
        } else if (util::starts_with(line, "RUN ")) {
            current.run.push_back(line.substr(4));
        } else if (line.starts_with("COPY ")) {
            current.copy.push_back(line.substr(5));
        } else if (line.starts_with("ENV ")) {
            current.env.push_back(line.substr(4));
        } else if (util::starts_with(line, "CMD ")) {
            current.cmd.push_back(line.substr(4));
        } else if (util::starts_with(line, "WORKDIR ")) current.workdir = util::trim(line.substr(8));
        else if (util::starts_with(line, "USER ")) current.user = util::trim(line.substr(5));
        else if (util::starts_with(line, "EXPOSE ")) current.expose.push_back(util::trim(line.substr(7)));
        else if (util::starts_with(line, "ENTRYPOINT ")) current.entrypoint.push_back(util::trim(line.substr(11)));
        else if (util::starts_with(line, "VOLUME ")) current.volumes.push_back(util::trim(line.substr(7)));
    }
    if (have_stage) podfile.stages.push_back(current);
    return podfile;
}

} // namespace image
} // namespace dompod
