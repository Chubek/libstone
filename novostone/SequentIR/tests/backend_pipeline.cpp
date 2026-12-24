#include "sequentir/scheduling.hpp"

#include <iostream>
#include <stdexcept>

namespace {
using namespace sequentir;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class RecordingBackend : public Backend {
public:
    mutable std::string stages;

    void schedule(const Program& p, const Target&, Schedule& s) const override {
        stages += 'S';
        verify_schedule(p, s);
    }
    void select(const Program& p, const Target& t, Schedule& s) const override {
        stages += 'I';
        Backend::select(p, t, s);
    }
    void allocate(const Program& p, Schedule& s) const override {
        stages += 'A';
        Backend::allocate(p, s);
    }
    std::string emit(const Program&, const Target&, const Schedule& s) const override {
        stages += 'E';
        const auto& join = s.at("work").at("entry");
        check(join.order == std::vector<std::size_t>{0, 2, 1, 3}, "pipeline changed the schedule");
        check(join.selected.size() == 4 && join.selected[2] == "+", "selection did not run");
        check(join.slots.count("b") == 1, "allocation did not run");
        return "expected";
    }
};

void pipeline() {
    const auto p = parse("sequent 1\nfunc work u32\njoin entry x:u32 y:u32\n"
                         "cut mul x 3 -> a:u32\ncut mul y 7 -> b:u32\n"
                         "cut add a 1 -> c:u32\ncut add c b -> out:u32\nreturn out\nend\n");
    const auto c = target("c");
    const auto source = backend("c");
    check(compile(p, *c, *source) == compile(p, *c, *source, {}),
          "pipeline options changed default compilation");
    check(schedule_firestone(p, *c).at("work").at("entry").order ==
          std::vector<std::size_t>{0, 1, 2, 3}, "unexpected default Firestone order");

    FirestoneScheduleOptions machine;
    machine.issue_width = 2;
    machine.resources.emplace("multiplier", 1);
    machine.resource = [](const Cut& cut) {
        return cut.op == "mul" ? ScheduleResource{"multiplier", 5, 1} : ScheduleResource{};
    };
    RecordingBackend recording;
    const PipelineOptions pipeline{[&](const Program& program, const Target& target) {
        recording.stages += 'P';
        return schedule_firestone(program, target, machine);
    }};
    check(compile(p, *c, recording, pipeline) == "expected", "pipeline dropped emission result");
    check(recording.stages == "PSIAE", "pipeline ran stages in the wrong order");

    const PipelineOptions invalid{[](const Program&, const Target&) { return Schedule{}; }};
    recording.stages.clear();
    try {
        compile(p, *c, recording, invalid);
        throw std::runtime_error("accepted a missing initial schedule");
    } catch (const Error&) {
        check(recording.stages.empty(), "invalid initial schedule reached the backend");
    }

    machine.resources.erase("multiplier");
    try {
        schedule_firestone(p, *c, machine);
        throw std::runtime_error("accepted an unavailable resource");
    } catch (const Error& e) {
        check(std::string(e.what()).find("work/entry") != std::string::npos,
              "resource diagnostic omitted the join");
    }
}

void effects() {
    const auto p = parse("sequent 1\nextern ext u32 native external ext u32\n"
                         "func f u32\njoin start x:u32\n"
                         "cut call.ext 1 -> unused:u32\ncut call.ext x -> a:u32\n"
                         "cut mul a 2 -> r:u32\njump done r\n"
                         "join done answer:u32\nreturn answer\nend\n");
    const auto target = sequentir::target("python");
    const auto scheduled = schedule_firestone(p, *target);
    check(scheduled.at("f").at("start").order == std::vector<std::size_t>{0, 1, 2},
          "Firestone changed effect order");
    check(scheduled.at("f").at("done").order.empty(), "Firestone omitted an empty join");
}
} // namespace

int main() {
    try {
        pipeline();
        effects();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
