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
struct LoopIR { std::uint64_t horizon=0; Policy policy=Policy::fifo; std::vector<Timer> timers; std::vector<Preference> preferences; };
struct Limits { std::size_t source_bytes=65536, timers=128, preferences=64, events=100000; };
struct PolicyProof { Rank rank=Rank::fifo; std::string query, certificate; };
struct Event { std::uint64_t time; std::string timer, payload; bool operator==(const Event&)const=default; };
LoopIR parse(std::string_view source, Limits limits={});
PolicyProof compile(const LoopIR&, Limits limits={});
bool verify(const LoopIR&, const PolicyProof&, Limits limits={});
// time is the planned offset; observed is the backend's elapsed time from
// the execution origin. Virtual execution guarantees equality.
using Handler=std::function<void(const Event&,std::uint64_t observed)>;
class Routes {
    std::map<std::string,Handler> routes_;
public:
    void bind(std::string emission,Handler);
    void dispatch(const Event&,std::uint64_t observed) const;
};
std::vector<Event> run(const LoopIR&, const PolicyProof&, Limits limits={});
std::vector<Event> execute(const LoopIR&, const PolicyProof&, evt_backend,
                           Handler handler={}, Limits limits={});
std::string serialize(const PolicyProof&);
PolicyProof deserialize(std::string_view);
std::string_view rank_name(Rank);
}
