#pragma once
#include "shiba30.h"
#include <filesystem>
#include <set>
#include <string>

namespace shiba_app {
std::string readFile(const std::filesystem::path &);

struct Extensions {
    sh_context *context;
    std::set<std::string> scriptSinks;

    void hook(const std::string &kind, const std::string &name, const std::string &language,
              const std::string &source);
    void atx(const std::string &slot, const std::string &kind, const std::string &grammar);
    void stage(const std::string &phase, const std::string &source);
    void pipeline(const std::string &source);
    void loadManifest(const std::filesystem::path &);

  private:
    void check(int ok) const;
};
} // namespace shiba_app
