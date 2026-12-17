#include "cli/app.hpp"
#include "util/logging.hpp"

namespace dompod {
namespace cli {
namespace commands {

int pull(const std::vector<std::string> &args) {
    auto logger = util::get_logger("pull");
    logger->info("pull command invoked");
    return 0;
}

} // namespace commands
} // namespace cli
} // namespace dompod
