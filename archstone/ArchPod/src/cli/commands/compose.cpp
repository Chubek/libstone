#include "cli/app.hpp"
#include "util/logging.hpp"

namespace dompod {
namespace cli {
namespace commands {

int compose(const std::vector<std::string> &args) {
    auto logger = util::get_logger("compose");
    logger->info("compose command invoked");
    return 0;
}

} // namespace commands
} // namespace cli
} // namespace dompod
