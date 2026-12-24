#pragma once

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace moonpie::batteries {

struct BatteryInfo {
    std::string name;
    std::filesystem::path root;
    std::filesystem::path entrypoint;
};

class BatteryError : public std::runtime_error {
public:
    explicit BatteryError(const std::string& message)
        : std::runtime_error(message) {}
};

class BatteryRegistry {
public:
    void discover(const std::filesystem::path& root) {
        batteries_.clear();
        if (!std::filesystem::exists(root)) {
            throw BatteryError("battery root does not exist: " + root.string());
        }

        for (const auto& entry : std::filesystem::directory_iterator(root)) {
            if (!entry.is_directory()) {
                continue;
            }

            const auto init_path = entry.path() / "init.lua";
            if (!std::filesystem::exists(init_path)) {
                continue;
            }

            batteries_.push_back(BatteryInfo{
                entry.path().filename().string(),
                entry.path(),
                init_path
            });
        }

        std::sort(batteries_.begin(), batteries_.end(), [](const BatteryInfo& left, const BatteryInfo& right) {
            return left.name < right.name;
        });
    }

    [[nodiscard]] std::size_t size() const {
        return batteries_.size();
    }

    [[nodiscard]] const std::vector<BatteryInfo>& list() const {
        return batteries_;
    }

    [[nodiscard]] const BatteryInfo& require(const std::string& name) const {
        for (const auto& battery : batteries_) {
            if (battery.name == name) {
                return battery;
            }
        }
        throw BatteryError("unknown battery: " + name);
    }

private:
    std::vector<BatteryInfo> batteries_;
};

} // namespace moonpie::batteries
