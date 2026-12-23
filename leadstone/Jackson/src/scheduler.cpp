#include "dombuild/scheduler.h"
#include "dombuild/dep_graph.h"
#include <algorithm>
#include <queue>

namespace dombuild {

Scheduler::Scheduler(DependencyGraph &graph) : graph_(graph) {}

Scheduler::~Scheduler() = default;

std::vector<ScheduleItem> Scheduler::schedule(const StringList &target_names) {
    std::vector<ScheduleItem> items;
    auto order = graph_.topological_sort();

    for (const auto &name : order) {
        auto *node = graph_.find_node(name);
        if (!node) continue;

        bool needed = target_names.empty();
        if (!needed) {
            for (const auto &tn : target_names) {
                if (name == tn) { needed = true; break; }
            }
        }
        if (!needed) continue;

        ScheduleItem item;
        item.target_name = name;
        item.target = node->target;
        items.push_back(item);
    }
    return items;
}

std::vector<std::vector<ScheduleItem>> Scheduler::schedule_parallel(int max_parallel) {
    std::vector<std::vector<ScheduleItem>> waves;
    std::unordered_map<std::string, int> remaining_deps;
    std::unordered_map<std::string, std::vector<std::string>> dependents;

    for (const auto &kv : graph_.nodes()) {
        remaining_deps[kv.first] = static_cast<int>(kv.second.dependencies.size());
    }
    for (const auto &kv : graph_.nodes()) {
        for (const auto &dep : kv.second.dependencies) {
            dependents[dep].push_back(kv.first);
        }
    }

    std::queue<std::string> ready;
    for (const auto &kv : remaining_deps) {
        if (kv.second == 0) ready.push(kv.first);
    }

    while (!ready.empty()) {
        std::vector<ScheduleItem> wave;
        const int slots = std::min(static_cast<int>(ready.size()), std::max(1, max_parallel));

        std::vector<std::string> scheduled;
        scheduled.reserve(slots);
        for (int i = 0; i < slots; ++i) {
            scheduled.push_back(ready.front());
            ready.pop();
        }

        for (const auto &name : scheduled) {
            auto *node = graph_.find_node(name);
            if (node) {
                ScheduleItem item;
                item.target_name = name;
                item.target = node->target;
                wave.push_back(item);
            }

            auto it = dependents.find(name);
            if (it != dependents.end()) {
                for (const auto &dependent : it->second) {
                    auto jt = remaining_deps.find(dependent);
                    if (jt == remaining_deps.end()) continue;
                    if (--jt->second == 0) {
                        ready.push(dependent);
                    }
                }
            }
        }

        waves.push_back(std::move(wave));
    }

    return waves;
}

std::vector<std::string> Scheduler::critical_path() const {
    auto order = graph_.topological_sort();
    std::unordered_map<std::string, int> longest;
    int max_len = 0;
    std::string max_node;

    for (const auto &name : order) {
        int len = 1;
        auto *node = graph_.find_node(name);
        if (node) {
            for (const auto &dep : node->dependencies) {
                auto it = longest.find(dep);
                if (it != longest.end()) {
                    len = std::max(len, it->second + 1);
                }
            }
        }
        longest[name] = len;
        if (len > max_len) {
            max_len = len;
            max_node = name;
        }
    }

    std::vector<std::string> path;
    std::string cur = max_node;
    while (!cur.empty()) {
        path.push_back(cur);
        auto *node = graph_.find_node(cur);
        std::string best_dep;
        int best_len = 0;
        if (node) {
            for (const auto &dep : node->dependencies) {
                auto it = longest.find(dep);
                if (it != longest.end() && it->second > best_len) {
                    best_len = it->second;
                    best_dep = dep;
                }
            }
        }
        cur = best_dep;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

std::vector<std::string> Scheduler::bottlenecks() const {
    return critical_path();
}

} // namespace dombuild
