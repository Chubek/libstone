#ifndef DOMBUILD_CONFIG_H
#define DOMBUILD_CONFIG_H

#include "dombuild/types.h"
#include <string>

namespace dombuild {

class BuildConfig {
public:
    BuildConfig() = default;

    void set(const std::string &key, const std::string &value);
    std::string get(const std::string &key, const std::string &default_val = "") const;
    bool has(const std::string &key) const;

    void merge(const StringMap &overrides);
    void load_from_file(const std::string &path);

    const StringMap &values() const { return values_; }

private:
    StringMap values_;
};

} // namespace dombuild

#endif // DOMBUILD_CONFIG_H
