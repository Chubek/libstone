#pragma once
#include <set>
#include <shiba30/diagnostics.hpp>
namespace shiba30 {
// File-granularity dependency tracking. The caller supplies resolved includes.
class incremental_project {
    source_manager files;
    std::map<string, std::set<string>> users, deps;
    std::set<string> dirty;
    void mark(const string &file) {
        std::vector<string> work{file};
        std::set<string> seen;
        while (!work.empty()) {
            auto f = work.back();
            work.pop_back();
            if (!seen.insert(f).second)
                continue;
            dirty.insert(f);
            auto &u = users[f];
            work.insert(work.end(), u.begin(), u.end());
        }
    }
    std::set<string> known;

  public:
    const source_manager &sources() const { return files; }
    const auto &pending() const { return dirty; }
    void update(const string &file, string bytes) {
        if (known.contains(file) && files.source(file) == bytes)
            return;
        files.put(file, std::move(bytes));
        known.insert(file);
        mark(file);
    }
    void patch(const string &file, std::vector<edit> edits) {
        update(file, apply_edits(files, file, std::move(edits)));
    }
    void dependencies(const string &file, std::set<string> next) {
        if (deps[file] == next)
            return;
        for (auto &d : deps[file])
            users[d].erase(file);
        for (auto &d : next)
            users[d].insert(file);
        deps[file] = std::move(next);
        mark(file);
    }
    template <class F> bool rebuild(const string &file, F &&build) {
        if (!dirty.contains(file))
            return false;
        std::invoke(std::forward<F>(build), file, files.source(file));
        dirty.erase(file);
        return true;
    }
};
} // namespace shiba30
