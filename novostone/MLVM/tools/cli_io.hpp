#ifndef MLVM_TOOLS_CLI_IO_HPP
#define MLVM_TOOLS_CLI_IO_HPP

#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <cstdlib>

namespace mlvm_cli {
namespace fs = std::filesystem;

struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

inline std::string read_file(const fs::path &path,
                             std::size_t limit = std::numeric_limits<std::size_t>::max()) {
    if (!fs::is_regular_file(path)) {
        throw std::runtime_error("expected a regular file: " + path.string());
    }
    std::ifstream input(path, std::ios::binary);
    std::string text;
    char buffer[8192];
    do {
        input.read(buffer, sizeof(buffer));
        const auto count = static_cast<std::size_t>(input.gcount());
        if (count > limit - text.size()) {
            throw std::runtime_error("file exceeds input limit: " + path.string());
        }
        text.append(buffer, count);
    } while (input);
    if (!input.eof() || input.bad()) {
        throw std::runtime_error("cannot read: " + path.string());
    }
    return text;
}

inline std::string read_text(const fs::path &path,
                             std::size_t limit = std::numeric_limits<std::size_t>::max()) {
    auto text = read_file(path, limit);
    if (text.find('\0') != std::string::npos) {
        throw std::runtime_error("embedded NUL in text file: " + path.string());
    }
    return text;
}

inline void write_text(const fs::path &path, std::string_view text) {
    std::ofstream output(path, std::ios::binary);
    output << text;
    output.close();
    if (!output) {
        throw std::runtime_error("cannot write: " + path.string());
    }
}

inline void check_distinct(const fs::path &input, const fs::path &output) {
    if (fs::exists(output) && fs::equivalent(input, output)) {
        throw std::runtime_error("output refers to input file: " + input.string());
    }
}

class StagingDirectory {
public:
    explicit StagingDirectory(const fs::path &destination) {
        auto pattern = (destination.parent_path() / ".mlvm-XXXXXX").string();
        std::vector<char> buffer(pattern.begin(), pattern.end());
        buffer.push_back('\0');
        const char *created = mkdtemp(buffer.data());
        if (!created) {
            throw std::runtime_error("cannot create staging directory for: " + destination.string());
        }
        path = created;
    }

    StagingDirectory(const StagingDirectory &) = delete;
    StagingDirectory &operator=(const StagingDirectory &) = delete;

    ~StagingDirectory() {
        std::error_code error;
        fs::remove_all(path, error);
    }

    fs::path path;
};

inline void publish_file(const fs::path &staged, const fs::path &destination) {
    const auto type = fs::symlink_status(destination).type();
    if (type != fs::file_type::not_found && type != fs::file_type::regular) {
        throw std::runtime_error("output destination is not a regular file: " + destination.string());
    }
    fs::rename(staged, destination);
}

inline void write_output(const fs::path &destination, std::string_view text) {
    StagingDirectory staging(destination);
    const auto file = staging.path / "output";
    write_text(file, text);
    publish_file(file, destination);
}
}

#endif
