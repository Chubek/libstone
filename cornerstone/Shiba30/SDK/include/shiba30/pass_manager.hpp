#pragma once
#include <shiba30/analysis_manager.hpp>
namespace shiba30 {
template <class Unit> class pass_manager {
    using pass_fn = std::function<bool(Unit &, analysis_manager &)>;
    std::vector<std::pair<string, pass_fn>> passes;

  public:
    void add(string name, pass_fn fn) {
        if (!fn || name.empty())
            throw error("invalid pass");
        passes.emplace_back(std::move(name), std::move(fn));
    }
    std::vector<string> run(Unit &u, analysis_manager &cache) const {
        std::vector<string> changed;
        for (auto &[name, fn] : passes) {
            try {
                if (fn(u, cache)) {
                    cache.invalidate();
                    changed.push_back(name);
                }
            } catch (...) {
                cache.invalidate();
                std::throw_with_nested(error("pass failed: " + name));
            }
        }
        return changed;
    }
};
} // namespace shiba30
