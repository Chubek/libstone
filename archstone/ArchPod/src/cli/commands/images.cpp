#include "cli/app.hpp"
#include "util/logging.hpp"

namespace dompod {
namespace cli {
namespace commands {

int images(const std::vector<std::string> &args) {
    auto logger = util::get_logger("images");
    logger->info("images command invoked");
    return 0;
}

} // namespace commands
} // namespace cli
} // namespace dompod
