#include <archcompute/dag.hpp>
#ifdef ARCHCOMPUTE_LIBEVT
#include <libevt/evt.h>
#include <algorithm>
#include <chrono>
#include <queue>

namespace archcompute {
namespace {
void check_evt(int status) {
    if (status != EVT_OK) throw std::runtime_error(std::string("LibEvt: ") + evt_strerror(status));
}

class Job : public std::enable_shared_from_this<Job> {
    struct NodeState {
        std::vector<std::size_t> consumers;
        std::size_t pending_inputs{}, remaining_users{}, begin{}, end{}, pending_tiles{};
        bool output{}, allocated{};
        double rank{};
        Words partials;
    };

    struct ReadyTile {
        double rank;
        std::size_t index;
        bool operator<(const ReadyTile& other) const {
            if (rank != other.rank) return rank < other.rank;
            return index > other.index;
        }
    };

    struct Domain {
        std::priority_queue<ReadyTile> ready;
        bool busy{};
    };

    struct Work {
        std::shared_ptr<Job> job;
        std::size_t tile;
        std::exception_ptr error;
    };

    Program program_;
    Plan plan_;
    std::vector<Provider> providers_;
    std::vector<Words> values_;
    std::vector<NodeState> nodes_;
    std::vector<const Provider*> tile_providers_;
    std::vector<Domain*> tile_domains_;
    std::map<std::string, Domain> domains_;
    std::size_t active_{};
    std::size_t remaining_tiles_;
    std::exception_ptr error_;
    Result result_;
    std::promise<Result> promise_;
    std::stop_token stop_;

    void add_dependency(std::size_t producer, std::size_t consumer) {
        nodes_[producer].consumers.push_back(consumer);
        ++nodes_[producer].remaining_users;
        ++nodes_[consumer].pending_inputs;
    }

    void allocate(std::size_t index) {
        auto& state = nodes_[index];
        if (state.allocated) return;
        const auto& node = program_.nodes[index];
        values_[index].resize(node.count);
        if (node.op == AC_SUM) state.partials.resize(state.end - state.begin);
        state.allocated = true;
    }

    void enqueue(std::size_t index) {
        const auto& node = nodes_[index];
        for (auto tile = node.begin; tile < node.end; ++tile)
            tile_domains_[tile]->ready.push({node.rank, tile});
    }

    void release_value(std::size_t index) {
        if (!nodes_[index].remaining_users && !nodes_[index].output) Words{}.swap(values_[index]);
    }

    void release_operand(std::size_t index) {
        --nodes_[index].remaining_users;
        release_value(index);
    }

    void complete_node(std::size_t index) {
        const auto& node = program_.nodes[index];
        auto& state = nodes_[index];
        if (node.op == AC_SUM) {
            Word total = 0;
            for (auto partial : state.partials) total += partial;
            values_[index][0] = total;
            Words{}.swap(state.partials);
        }
        release_operand(node.left);
        if (node.op != AC_SUM && node.right != node.left) release_operand(node.right);
        release_value(index);
        for (auto consumer : state.consumers)
            if (--nodes_[consumer].pending_inputs == 0) enqueue(consumer);
    }

    void execute(std::size_t index) {
        const auto& tile = plan_.tiles[index];
        const auto& node = program_.nodes[tile.node];
        auto a = std::span<const Word>(values_[node.left]).subspan(tile.offset, tile.count);
        auto b = node.op == AC_SUM ? std::span<const Word>{} :
            std::span<const Word>(values_[node.right]).subspan(tile.offset, tile.count);
        auto out = node.op == AC_SUM ?
            std::span<Word>(nodes_[tile.node].partials).subspan(index - nodes_[tile.node].begin, 1) :
            std::span<Word>(values_[tile.node]).subspan(tile.offset, tile.count);
        const auto start = std::chrono::steady_clock::now();
        tile_providers_[index]->execute(node.type, node.op, a, b, out);
        const auto duration = std::chrono::steady_clock::now() - start;
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count();
        result_.samples[index] = {tile.node, tile.offset, tile.count, tile.resource,
                                  static_cast<std::uint64_t>(std::max<std::int64_t>(1, ns))};
    }

    static void run_tile(void* data) noexcept {
        auto& work = *static_cast<Work*>(data);
        if (work.job->stop_.stop_requested()) return;
        try { work.job->execute(work.tile); }
        catch (...) { work.error = std::current_exception(); }
    }

    static void after_tile(evt_loop* loop, evt_id, int status, void* data) noexcept {
        auto& work = *static_cast<Work*>(data);
        auto& job = *work.job;
        --job.active_;
        job.tile_domains_[work.tile]->busy = false;
        try {
            if (!job.error_ && work.error) job.error_ = work.error;
            if (!job.error_ && !job.stop_.stop_requested()) {
                if (status == EVT_ECANCELLED) throw DagCancelledV3();
                check_evt(status);
                const auto index = job.plan_.tiles[work.tile].node;
                if (--job.nodes_[index].pending_tiles == 0) job.complete_node(index);
                --job.remaining_tiles_;
            }
        } catch (...) { job.error_ = std::current_exception(); }
        job.drive(loop);
    }

    void dispatch(evt_loop* loop, Domain& domain) {
        const auto tile = domain.ready.top().index;
        allocate(plan_.tiles[tile].node);
        auto work = std::make_unique<Work>(Work{shared_from_this(), tile, {}});
        evt_id id{};
        check_evt(evt_work_submit(loop, run_tile, after_tile, work.get(),
            [](void* data) { delete static_cast<Work*>(data); }, &id));
        (void)work.release();
        domain.ready.pop();
        domain.busy = true;
        ++active_;
    }

    void drive(evt_loop* loop) noexcept {
        try {
            if (!error_ && !stop_.stop_requested()) {
                for (auto& [name, domain] : domains_) {
                    if (stop_.stop_requested()) break;
                    if (!domain.busy && !domain.ready.empty()) dispatch(loop, domain);
                }
            }
        } catch (...) { error_ = std::current_exception(); }

        if (active_) return;
        try {
            if (error_) std::rethrow_exception(error_);
            if (stop_.stop_requested()) throw DagCancelledV3();
            if (remaining_tiles_) throw std::logic_error("DAG scheduler stalled");
            for (auto index : program_.outputs) {
                const auto& node = program_.nodes[index];
                result_.outputs.emplace(node.name, Value{node.type, std::move(values_[index])});
            }
            promise_.set_value(std::move(result_));
        } catch (...) { promise_.set_exception(std::current_exception()); }
    }

public:
    Job(Program program, Plan plan, Bindings bindings, std::vector<Provider> providers,
        const Options& options, std::stop_token stop)
        : program_(std::move(program)), plan_(std::move(plan)), providers_(std::move(providers)),
          values_(program_.nodes.size()), nodes_(program_.nodes.size()), remaining_tiles_(plan_.tiles.size()),
          stop_(std::move(stop)) {
        std::size_t tile_index = 0, words = 0;
        for (std::size_t i = 0; i < program_.nodes.size(); ++i) {
            const auto& node = program_.nodes[i];
            auto& state = nodes_[i];
            words += node.count; // aggregate value budget already checked by Engine::verify
            if (node.op == AC_INPUT) {
                auto input = bindings.extract(node.name);
                if (input.empty() || input.mapped().size() != node.count)
                    throw std::invalid_argument("missing or wrong-size DAG input");
                values_[i] = std::move(input.mapped());
                continue;
            }
            add_dependency(node.left, i);
            if (node.op != AC_SUM && node.right != node.left) add_dependency(node.right, i);
            state.begin = tile_index;
            while (tile_index < plan_.tiles.size() && plan_.tiles[tile_index].node == i) {
                const auto& tile = plan_.tiles[tile_index++];
                auto provider = std::find_if(providers_.begin(), providers_.end(), [&](const auto& candidate) {
                    return candidate.resource.id == tile.resource;
                });
                tile_providers_.push_back(&*provider); // verified against the same registry
                tile_domains_.push_back(&domains_[options.parallel ? provider->resource.domain : "serial"]);
                if (options.parallel) state.rank += tile.estimated_ns;
            }
            state.end = tile_index;
            state.pending_tiles = state.end - state.begin;
            if (node.op == AC_SUM) words += state.pending_tiles;
        }
        if (!bindings.empty()) throw std::invalid_argument("unexpected DAG input");
        if (words > options.max_live_bytes / sizeof(Word))
            throw std::invalid_argument("DAG values and reduction staging exceed host budget");
        for (auto index : program_.outputs) nodes_[index].output = true;

        for (std::size_t i = nodes_.size(); i-- > 0;) {
            double downstream = 0;
            for (auto consumer : nodes_[i].consumers) downstream = std::max(downstream, nodes_[consumer].rank);
            nodes_[i].rank += downstream;
        }
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            if (program_.nodes[i].op == AC_INPUT) {
                release_value(i);
                for (auto consumer : nodes_[i].consumers) --nodes_[consumer].pending_inputs;
            }
        }
        for (std::size_t i = 0; i < nodes_.size(); ++i)
            if (!nodes_[i].pending_inputs) enqueue(i);
        result_.samples.resize(plan_.tiles.size());
    }

    std::future<Result> post(evt_loop* loop) {
        auto future = promise_.get_future();
        auto context = std::make_unique<std::shared_ptr<Job>>(shared_from_this());
        evt_id id{};
        check_evt(evt_post_ex(loop,
            [](evt_loop* owner, evt_id, void* data) { (*static_cast<std::shared_ptr<Job>*>(data))->drive(owner); },
            context.get(), [](void* data) { delete static_cast<std::shared_ptr<Job>*>(data); }, &id));
        (void)context.release();
        return future;
    }
};
}

bool dag_available_v3() noexcept { return true; }

DagJobV3 Engine::submit_dag_v3(evt_loop* loop, Program program, Plan plan, Bindings bindings,
                             const Options& options) const {
    if (!loop || !(evt_capabilities(loop) & EVT_CAP_WORK))
        throw std::invalid_argument("DAG execution requires a native LibEvt loop with workers");
    verify(program, plan, options);
    std::stop_source cancellation;
    auto job = std::make_shared<Job>(std::move(program), std::move(plan), std::move(bindings), providers_,
                                     options, cancellation.get_token());
    return {job->post(loop), std::move(cancellation)};
}
}
#else
namespace archcompute {
bool dag_available_v3() noexcept { return false; }
DagJobV3 Engine::submit_dag_v3(evt_loop*, Program, Plan, Bindings, const Options&) const {
    throw std::runtime_error("LibEvt DAG support not built");
}
}
#endif
