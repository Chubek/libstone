#ifndef DOMPOD_CLI_FORMATTER_HPP
#define DOMPOD_CLI_FORMATTER_HPP

#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace dompod {
namespace cli {

enum class OutputFormat { Plain, Json, Table };

class Formatter {
public:
    explicit Formatter(OutputFormat fmt);
    void print_container_list(const nlohmann::json &containers);
    void print_image_list(const nlohmann::json &images);
    void print_status(const std::string &message);
    void print_error(const std::string &message);

private:
    OutputFormat format_;
    void print_table(const std::vector<std::string> &headers,
                     const std::vector<std::vector<std::string>> &rows);
    void print_json(const nlohmann::json &data);
};

} // namespace cli
} // namespace dompod

#endif
