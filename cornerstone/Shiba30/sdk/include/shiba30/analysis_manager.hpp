#pragma once
#include <any>
#include <shiba30/sdk.hpp>
#include <typeindex>
namespace shiba30 {
// One cache per unit. References expire on invalidation.
class analysis_manager {
    std::map<std::pair<std::type_index, string>, std::any> cache;

  public:
    template <class T, class F> const T &get(string name, F &&compute) {
        auto key = std::make_pair(std::type_index(typeid(T)), std::move(name));
        auto it = cache.find(key);
        if (it == cache.end())
            it = cache.emplace(key, T(std::invoke(std::forward<F>(compute)))).first;
        return std::any_cast<const T &>(it->second);
    }
    void invalidate() { cache.clear(); }
    void invalidate(string_view name) {
        std::erase_if(cache, [&](auto &entry) { return entry.first.second == name; });
    }
};
} // namespace shiba30
