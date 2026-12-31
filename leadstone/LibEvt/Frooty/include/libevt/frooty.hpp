#pragma once
#include <libevt/evt.h>
#include <functional>
#include <map>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
namespace libevt::frooty {
enum class Policy { fifo, priority, shortest, synth };
enum class Rank { fifo, priority, neg_priority, interval, neg_interval };
struct Timer { std::string name,emit; std::uint64_t delay=0, repeat=0; std::int64_t priority=0; };
struct Preference { std::string before,after; };
enum class WorkerKind { poll };
struct Worker {
    std::string name, descriptor, emit;
    WorkerKind kind=WorkerKind::poll;
    unsigned interests=0;
};
struct LoopIR {
    std::uint64_t horizon=0;
    Policy policy=Policy::fifo;
    std::vector<Timer> timers;
    std::vector<Preference> preferences;
    std::vector<Worker> workers;
};
struct Limits { std::size_t source_bytes=65536, timers=128, preferences=64, events=100000, workers=128; };
struct PolicyProof { Rank rank=Rank::fifo; std::string query, certificate; };
struct Event {
    std::uint64_t time;
    std::string timer, payload;
    std::string worker;
    int status=EVT_OK;
    unsigned events=0;
    bool operator==(const Event&)const=default;
};
LoopIR parse(std::string_view source, Limits limits={});
PolicyProof compile(const LoopIR&, Limits limits={});
bool verify(const LoopIR&, const PolicyProof&, Limits limits={});
// For timers, time is the planned offset; for workers, time equals observed.
// Observed is the backend's elapsed time from the execution origin.
using Handler=std::function<void(const Event&,std::uint64_t observed)>;
class Routes {
    std::map<std::string,Handler> routes_;
public:
    void bind(std::string emission,Handler);
    // Validate all declared emissions before executing any handlers.
    void validate(const LoopIR&) const;
    void dispatch(const Event&,std::uint64_t observed) const;
};
std::vector<Event> run(const LoopIR&, const PolicyProof&, Limits limits={});
std::vector<Event> execute(const LoopIR&, const PolicyProof&, evt_backend,
                            Handler handler={}, Limits limits={});
// Descriptors are borrowed until execution returns. Each poll worker
// delivers once at most; pending workers are cancelled at the run horizon.
using WorkerBindings=std::map<std::string,std::intptr_t>;
std::vector<Event> execute_with_workers(const LoopIR&, const PolicyProof&, evt_backend,
                                        const WorkerBindings&, Handler handler={}, Limits limits={});
std::string serialize(const PolicyProof&);
PolicyProof deserialize(std::string_view);
std::string_view rank_name(Rank);
}
