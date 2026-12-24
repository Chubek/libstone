#pragma once

#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#include <random>
#endif

namespace jiterati::detail {

/// Private workspace for file-based tooling; the filesystem reserves its name.
class TemporaryDirectory {
public:
    explicit TemporaryDirectory(std::string const& stem) {
        auto base = std::filesystem::temp_directory_path();
#if defined(_WIN32)
        std::random_device random;
        for (int attempt = 0; attempt < 32; ++attempt) {
            auto candidate = base / (stem + "-" + std::to_string(random()) + "-" + std::to_string(random()));
            if (std::filesystem::create_directory(candidate)) {
                path_ = std::move(candidate);
                return;
            }
        }
        throw std::system_error(std::make_error_code(std::errc::file_exists), stem);
#else
        auto pattern = (base / (stem + "-XXXXXX")).string();
        if (!::mkdtemp(pattern.data())) throw std::system_error(errno, std::generic_category(), stem);
        path_ = std::move(pattern);
#endif
    }

    TemporaryDirectory(TemporaryDirectory const&) = delete;
    TemporaryDirectory& operator=(TemporaryDirectory const&) = delete;

    ~TemporaryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    std::filesystem::path const& path() const { return path_; }

private:
    std::filesystem::path path_;
};

} // namespace jiterati::detail
