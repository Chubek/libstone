#ifndef DOMBUILD_SCHEDULER_H
#define DOMBUILD_SCHEDULER_H

#include "dombuild/types.h"
#include <vector>
#include <string>
#include <queue>
#include <functional>

namespace dombuild {

class DependencyGraph;

struct ScheduleItem {
    std::string target_name;
    BuildTarget target;
    int priority = 0;
};

class Scheduler {
public:
    explicit Scheduler(DependencyGraph &graph);
    ~Scheduler();

    std::vector<ScheduleItem> schedule(const StringList &target_names);
    std::vector<std::vector<ScheduleItem>> schedule_parallel(int max_parallel);

    std::vector<std::string> critical_path() const;
    std::vector<std::string> bottlenecks() const;

    void set_jobs(int jobs) { jobs_ = jobs; }

private:
    DependencyGraph &graph_;
    int jobs_ = 1;
    StringList ready_queue_;
};

} // namespace dombuild

#endif // DOMBUILD_SCHEDULER_H
