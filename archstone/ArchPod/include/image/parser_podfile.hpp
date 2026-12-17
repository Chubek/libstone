#ifndef DOMPOD_IMAGE_PARSER_PODFILE_HPP
#define DOMPOD_IMAGE_PARSER_PODFILE_HPP

#include <string>
#include <vector>
#include <map>

namespace dompod {
namespace image {

struct PodfileStage {
    std::string name;
    std::string base_image;
    std::vector<std::string> run;
    std::vector<std::string> copy;
    std::vector<std::string> env;
    std::vector<std::string> expose;
    std::string workdir;
    std::string user;
    std::vector<std::string> entrypoint;
    std::vector<std::string> cmd;
    std::vector<std::string> volumes;
};

struct Podfile {
    std::string syntax_version;
    std::vector<PodfileStage> stages;

    static Podfile parse(const std::string &path);
};

} // namespace image
} // namespace dompod

#endif
