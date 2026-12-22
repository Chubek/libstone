#ifndef MLVM_OPTIMIZATION_PASS_MANAGER_HPP
#define MLVM_OPTIMIZATION_PASS_MANAGER_HPP

#include <any>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace mlvm::optimization {

// A manager is bound to one IR object for its lifetime. Analysis names are
// unique within it; dependencies must be declared even on a cache hit.
// References returned by analysis() expire on invalidation. Not thread-safe.
template<class IR> class PassManager {
public:
    using Names = std::set<std::string>;
    using Pass = std::function<Names(IR &, PassManager &)>;

    explicit PassManager(IR &ir) : ir_(ir) {}

    template<class T, class Compute>
    const T &analysis(const std::string &name, Names dependencies, Compute compute)
    {
        if (name.empty() || dependencies.count(name))
            throw std::invalid_argument("invalid analysis name or dependency");
        auto found = cache_.find(name);
        if (found != cache_.end()) {
            if (found->second.dependencies != dependencies)
                throw std::invalid_argument("inconsistent analysis dependencies");
            return std::any_cast<const T &>(found->second.value);
        }
        if (!computing_.insert(name).second)
            throw std::logic_error("cyclic analysis dependency");
        try {
            T value = compute(ir_, *this);
            computing_.erase(name);
            auto [entry, inserted] = cache_.emplace(name, Entry{std::move(value), std::move(dependencies)});
            (void)inserted;
            return std::any_cast<const T &>(entry->second.value);
        } catch (...) {
            computing_.erase(name);
            throw;
        }
    }

    // Preserving an analysis does not preserve its dependencies implicitly.
    // A cached result is discarded if any transitive dependency is discarded.
    void invalidate(const Names &preserved = {})
    {
        Names invalid;
        for (const auto &[name, entry] : cache_)
            if (!preserved.count(name))
                invalid.insert(name);
        bool changed;
        do {
            changed = false;
            for (const auto &[name, entry] : cache_)
                if (!invalid.count(name))
                    for (const auto &dep : entry.dependencies)
                        if (invalid.count(dep) || !cache_.count(dep)) {
                            changed |= invalid.insert(name).second;
                            break;
                        }
        } while (changed);
        for (const auto &name : invalid)
            cache_.erase(name);
    }

    void add(Pass pass) { passes_.push_back(std::move(pass)); }

    void run()
    {
        for (const auto &pass : passes_) {
            try {
                invalidate(pass(ir_, *this));
            } catch (...) {
                // A failed pass may have partially modified the IR.
                invalidate();
                throw;
            }
        }
    }

private:
    struct Entry { std::any value; Names dependencies; };
    IR &ir_;
    std::map<std::string, Entry> cache_;
    Names computing_;
    std::vector<Pass> passes_;
};

} // namespace mlvm::optimization
#endif
