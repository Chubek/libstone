#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace yass {
std::string sha(std::string_view data);

// Invoke a trusted tool directly, with a deadline and bounded retained output.
std::string process(const std::vector<std::string>& argv, std::string_view input = {},
                    size_t max = 16 * 1024 * 1024, int seconds = 60);
std::string frontend(const char* grammar, std::string_view source);

class Bundle {
public:
    explicit Bundle(const std::string& output);
    ~Bundle();
    Bundle(const Bundle&) = delete;
    Bundle& operator=(const Bundle&) = delete;

    const std::filesystem::path& directory() const { return path_; }
    void require_unused(std::string_view name) const;
    void add(std::string_view name, std::string_view bytes);
    void add_executable(std::string_view name);
    void publish() const;

private:
    void cleanup() const;
    std::filesystem::path destination_, path_;
    std::string staging_;
    std::vector<std::string> files_;
};
}
