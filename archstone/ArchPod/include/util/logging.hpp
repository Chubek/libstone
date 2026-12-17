#ifndef DOMPOD_UTIL_LOGGING_HPP
#define DOMPOD_UTIL_LOGGING_HPP

#include <spdlog/spdlog.h>
#include <memory>

namespace dompod {
namespace util {

void init_logging(bool debug);
std::shared_ptr<spdlog::logger> get_logger(const std::string &name);

} // namespace util
} // namespace dompod

#endif
