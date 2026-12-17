#include "image/builder.hpp"
#include "image/parser_podfile.hpp"
#include "util/logging.hpp"
#include <stdexcept>

namespace dompod {
namespace image {

Builder::Builder(const BuildContext &ctx) : ctx_(ctx) {}

int Builder::build() {
    auto logger = util::get_logger("image");
    logger->info("Building image from: {}", ctx_.context_dir);
    try { parse_podfile(); } catch (...) { logger->error("Unable to parse PODFILE"); return -1; }
    if (parsed_.stages.empty()) return -1;
    execute_stages();
    return 0;
}

void Builder::parse_podfile() {
    auto logger = util::get_logger("image");
    auto path = ctx_.podfile_path.empty() ? ctx_.context_dir + "/PODFILE" : ctx_.podfile_path;
    parsed_ = Podfile::parse(path);
}

void Builder::execute_stages() {
    auto logger = util::get_logger("image");
    for (const auto &stage : parsed_.stages) {
        if (stage.base_image.empty()) throw std::runtime_error("stage missing FROM");
        commit_layer(stage.name.empty() ? stage.base_image : stage.name);
    }
}

void Builder::commit_layer(const std::string &layer_id) {
    auto logger = util::get_logger("image");
    logger->info("Committing layer: {}", layer_id);
}

} // namespace image
} // namespace dompod
