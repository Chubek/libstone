#include "dombuild/config.h"
#include <fstream>
#include <sstream>

namespace dombuild {

void BuildConfig::set(const std::string &key, const std::string &value) {
    values_[key] = value;
}

std::string BuildConfig::get(const std::string &key, const std::string &default_val) const {
    auto it = values_.find(key);
    return (it != values_.end()) ? it->second : default_val;
}

bool BuildConfig::has(const std::string &key) const {
    return values_.find(key) != values_.end();
}

void BuildConfig::merge(const StringMap &overrides) {
    for (const auto &kv : overrides) {
        values_[kv.first] = kv.second;
    }
}

void BuildConfig::load_from_file(const std::string &path) {
    std::ifstream file(path);
    if (!file.is_open()) return;

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto eq = line.find('=');
        if (eq != std::string::npos) {
            std::string key = line.substr(0, eq);
            std::string value = line.substr(eq + 1);
            while (!key.empty() && key.back() == ' ') key.pop_back();
            while (!value.empty() && value.front() == ' ') value.erase(0, 1);
            values_[key] = value;
        }
    }
}

} // namespace dombuild
