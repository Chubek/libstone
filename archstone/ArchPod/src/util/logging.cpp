#include "util/logging.hpp"
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/basic_file_sink.h>

namespace dompod {
namespace util {

void init_logging(bool debug) {
    auto level = debug ? spdlog::level::debug : spdlog::level::info;
    auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    console_sink->set_level(level);
    auto logger = std::make_shared<spdlog::logger>("dompod", console_sink);
    logger->set_level(level);
    spdlog::set_default_logger(logger);
    spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%n] [%^%l%$] %v");
}

std::shared_ptr<spdlog::logger> get_logger(const std::string &name) {
    auto logger = spdlog::get(name);
    if (logger) return logger;
    logger = spdlog::default_logger()->clone(name);
    spdlog::register_logger(logger);
    return logger;
}

} // namespace util
} // namespace dompod
