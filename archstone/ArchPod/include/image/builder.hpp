#ifndef DOMPOD_IMAGE_BUILDER_HPP
#define DOMPOD_IMAGE_BUILDER_HPP

#include <string>
#include <vector>
#include <nlohmann/json_fwd.hpp>
#include "parser_podfile.hpp"

namespace dompod {
namespace image {

struct BuildContext {
    std::string context_dir;
    std::string podfile_path;
    std::string output_tag;
    bool no_cache = false;
    bool squash = false;
};

class Builder {
public:
    explicit Builder(const BuildContext &ctx);
    int build();

private:
    BuildContext ctx_;
    Podfile parsed_;
    void parse_podfile();
    void execute_stages();
    void commit_layer(const std::string &layer_id);
};

} // namespace image
} // namespace dompod

#endif
