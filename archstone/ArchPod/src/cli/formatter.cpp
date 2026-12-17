#include "cli/formatter.hpp"
#include <iostream>
#include <iomanip>

namespace dompod {
namespace cli {

Formatter::Formatter(OutputFormat fmt) : format_(fmt) {}

void Formatter::print_container_list(const nlohmann::json &containers) {
    if (format_ == OutputFormat::Json) {
        print_json(containers);
        return;
    }
    std::vector<std::string> headers = {"ID", "IMAGE", "STATUS", "NAMES"};
    std::vector<std::vector<std::string>> rows;
    for (const auto &c : containers) {
        rows.push_back({
            c.value("id", ""),
            c.value("image", ""),
            c.value("status", ""),
            c.value("name", "")
        });
    }
    print_table(headers, rows);
}

void Formatter::print_image_list(const nlohmann::json &images) {
    if (format_ == OutputFormat::Json) {
        print_json(images);
        return;
    }
    std::vector<std::string> headers = {"REPOSITORY", "TAG", "IMAGE ID", "SIZE"};
    std::vector<std::vector<std::string>> rows;
    for (const auto &img : images) {
        rows.push_back({
            img.value("repository", ""),
            img.value("tag", ""),
            img.value("id", ""),
            img.value("size", "")
        });
    }
    print_table(headers, rows);
}

void Formatter::print_status(const std::string &message) {
    std::cout << message << std::endl;
}

void Formatter::print_error(const std::string &message) {
    std::cerr << "Error: " << message << std::endl;
}

void Formatter::print_table(const std::vector<std::string> &headers,
                            const std::vector<std::vector<std::string>> &rows) {
    for (const auto &h : headers) {
        std::cout << std::setw(20) << std::left << h;
    }
    std::cout << std::endl;
    for (const auto &row : rows) {
        for (const auto &col : row) {
            std::cout << std::setw(20) << std::left << col;
        }
        std::cout << std::endl;
    }
}

void Formatter::print_json(const nlohmann::json &data) {
    std::cout << data.dump(2) << std::endl;
}

} // namespace cli
} // namespace dompod
