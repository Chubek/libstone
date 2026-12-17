#include "cli/app.hpp"
#include "util/logging.hpp"

namespace dompod {
namespace cli {
namespace commands {

int ps(const std::vector<std::string> &args) {
    auto logger = util::get_logger("ps");
    logger->info("ps command invoked");
    return 0;
}

} // namespace commands
} // namespace cli
} // namespace dompod
