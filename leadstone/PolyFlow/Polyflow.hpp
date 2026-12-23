#ifndef POLYFLOW_HPP
#define POLYFLOW_HPP

#include "third_party/Grafitt/Grafitt.hpp"
#include "PolyflowData.hpp"
#include "PolyflowMonitor.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace polyflow {

using task_id = std::uint64_t;

enum class task_state { pending, ready, running, completed, failed, cancelled };
enum class priority : int { critical = 0, high = 1, normal = 2, low = 3, background = 4 };

inline std::string_view to_string(task_state state) noexcept {
  switch (state) {
    case task_state::pending: return "Pending";
    case task_state::ready: return "Ready";
    case task_state::running: return "Running";
    case task_state::completed: return "Completed";
    case task_state::failed: return "Failed";
    case task_state::cancelled: return "Cancelled";
  }
  return "Unknown";
}

struct task_metadata {
  std::string name;
  priority prio = priority::normal;
  std::optional<std::chrono::milliseconds> timeout;
};

class task_error : public std::runtime_error { public: using std::runtime_error::runtime_error; };
class scheduling_error : public std::runtime_error { public: using std::runtime_error::runtime_error; };

struct cancellation_token {
  std::atomic<bool> cancelled{false};
  bool is_cancelled() const noexcept { return cancelled.load(std::memory_order_relaxed); }
  void cancel() noexcept { cancelled.store(true, std::memory_order_relaxed); }
};

class task_base : public std::enable_shared_from_this<task_base> {
public:
  using fn_type = std::function<zethamem::Value(cancellation_token&)>;

  task_base(task_id id, task_metadata md, fn_type fn)
      : id_(id), metadata_(std::move(md)), fn_(std::move(fn)) {}

  task_id id() const noexcept { return id_; }
  const task_metadata& metadata() const noexcept { return metadata_; }
  task_state state() const noexcept { return state_.load(std::memory_order_acquire); }

  void add_dependency(task_id dep) { deps_.push_back(dep); }
  const std::vector<task_id>& dependencies() const noexcept { return deps_; }

  void set_state(task_state next) {
    std::lock_guard<std::mutex> lock(m_);
    if (!legal_transition(state_.load(std::memory_order_relaxed), next)) throw task_error("illegal task state transition");
    publish_state(next);
  }

  void cancel() {
    std::lock_guard lock(m_);
    if (!legal_transition(state(), task_state::cancelled)) return;
    token_.cancel();
    publish_state(task_state::cancelled);
  }

  template<typename F>
  std::shared_ptr<task_base> then(task_id next_id, task_metadata next_md, F&& cont) {
    auto prev = shared_from_this();
    auto next_fn = [prev, c = std::forward<F>(cont)](cancellation_token& tok) -> zethamem::Value {
      if (tok.is_cancelled()) throw task_error("continuation cancelled");
      auto v = prev->wait();
      return c(v, tok);
    };
    auto child = std::make_shared<task_base>(next_id, std::move(next_md), std::move(next_fn));
    child->add_dependency(id_);
    return child;
  }

  std::optional<zethamem::Value> try_get() const {
    std::lock_guard<std::mutex> lock(m_);
    return value_;
  }

  zethamem::Value wait() const {
    std::unique_lock<std::mutex> lock(m_);
    cv_.wait(lock, [&] {
      const auto s = state_.load(std::memory_order_acquire);
      return s == task_state::completed || s == task_state::failed || s == task_state::cancelled;
    });
    if (state() == task_state::cancelled) throw task_error("task cancelled");
    if (error_) std::rethrow_exception(error_);
    if (!value_) throw task_error("task completed without value");
    return *value_;
  }

  void run() {
    {
      std::lock_guard lock(m_);
      if (state() != task_state::ready && state() != task_state::pending) return;
      publish_state(task_state::running);
    }

    const auto start = std::chrono::steady_clock::now();
    try {
      std::jthread timer;
      if (metadata_.timeout && *metadata_.timeout > std::chrono::milliseconds::zero()) {
        timer = std::jthread([this, start](std::stop_token stop) {
          std::unique_lock lock(m_);
          timeout_cv_.wait_until(lock, stop, start + *metadata_.timeout, [&] {
            return state() != task_state::running;
          });
          if (!stop.stop_requested() && state() == task_state::running) token_.cancel();
        });
      }
      if (metadata_.timeout && *metadata_.timeout <= std::chrono::milliseconds::zero())
        throw task_error("task timeout exceeded");
      zethamem::Value out = fn_(token_);
      std::lock_guard lock(m_);
      if (state() != task_state::running) return;
      if (metadata_.timeout && std::chrono::steady_clock::now() - start >= *metadata_.timeout)
        throw task_error("task timeout exceeded");
      value_ = std::move(out);
      publish_state(task_state::completed);
    } catch (...) {
      std::lock_guard lock(m_);
      if (state() != task_state::running) return;
      error_ = std::current_exception();
      if (metadata_.timeout && std::chrono::steady_clock::now() - start >= *metadata_.timeout)
        error_ = std::make_exception_ptr(task_error("task timeout exceeded"));
      publish_state(task_state::failed);
    }
  }

private:
  friend class execution_context;

  void mark_ready() {
    std::lock_guard lock(m_);
    if (state() == task_state::pending) publish_state(task_state::ready);
  }

  void publish_state(task_state next) {
    state_.store(next, std::memory_order_release);
    cv_.notify_all();
    timeout_cv_.notify_all();
  }

  static bool legal_transition(task_state from, task_state to) {
    switch (from) {
      case task_state::pending: return to == task_state::ready || to == task_state::cancelled;
      case task_state::ready: return to == task_state::running || to == task_state::cancelled;
      case task_state::running: return to == task_state::completed || to == task_state::failed || to == task_state::cancelled;
      case task_state::completed:
      case task_state::failed:
      case task_state::cancelled: return false;
    }
    return false;
  }

  task_id id_;
  task_metadata metadata_;
  fn_type fn_;
  cancellation_token token_;
  std::vector<task_id> deps_;
  std::atomic<task_state> state_{task_state::pending};

  mutable std::mutex m_;
  mutable std::condition_variable cv_;
  std::condition_variable_any timeout_cv_;
  std::optional<zethamem::Value> value_;
  std::exception_ptr error_;
};

class task_graph {
public:
  using graph_t = grafitt::imperative_graph<task_id, std::string>;

  void add_task(const std::shared_ptr<task_base>& t) {
    if (!t) throw scheduling_error("cannot add a null task");
    if (!tasks_.emplace(t->id(), t).second) throw scheduling_error("duplicate task id");
    graph_.add_vertex(t->id());
    for (auto dep : t->dependencies()) {
      graph_.add_vertex(dep);
      graph_.add_edge(dep, t->id(), "dep");
    }
    refresh_metadata_row(*t);
  }

  void add_dependency(task_id predecessor, task_id successor) {
    if (!tasks_.contains(predecessor) || !tasks_.contains(successor))
      throw scheduling_error("unknown dependency endpoint");
    graph_.add_edge(predecessor, successor, "dep");
  }

  bool has_cycle() const {
    return topological_order().size() != graph_.nb_vertex();
  }

  std::vector<task_id> schedule() const {
    if (graph_.nb_vertex() != tasks_.size()) throw scheduling_error("missing dependency task");
    auto order = topological_order();
    if (order.size() != tasks_.size()) throw scheduling_error("graph contains cycle");
    return order;
  }

  const std::unordered_map<task_id, std::shared_ptr<task_base>>& tasks() const noexcept { return tasks_; }
  const graph_t& graph() const noexcept { return graph_; }
  zethamem::Table& metadata_table() noexcept { return metadata_; }

private:
  std::vector<task_id> topological_order() const {
    std::unordered_map<task_id, std::size_t> indeg;
    graph_.iter_vertex([&](task_id v) { indeg[v] = graph_.pred(v).size(); });

    std::deque<task_id> queue;
    for (const auto& [v, d] : indeg) if (d == 0) queue.push_back(v);

    std::vector<task_id> out;
    while (!queue.empty()) {
      const auto v = queue.front();
      queue.pop_front();
      out.push_back(v);

      for (auto n : graph_.succ(v)) {
        auto& dn = indeg[n];
        if (--dn == 0) queue.push_back(n);
      }
    }

    return out;
  }

  void refresh_metadata_row(const task_base& t) {
    if (metadata_.schema().columns.empty()) {
      zethamem::Schema schema;
      schema.table_name = "polyflow_task_metadata";
      schema.columns = {
          {"task_id", zethamem::ValueType::Int},
          {"name", zethamem::ValueType::String},
          {"priority", zethamem::ValueType::Int},
          {"timeout_ms", zethamem::ValueType::Int},
      };
      schema.rebuild_index();
      metadata_ = zethamem::Table(std::move(schema));
    }

    const std::int64_t timeout = t.metadata().timeout ? t.metadata().timeout->count() : -1;
    metadata_.insert({
        {"task_id", static_cast<std::int64_t>(t.id())},
        {"name", t.metadata().name},
        {"priority", static_cast<std::int64_t>(static_cast<int>(t.metadata().prio))},
        {"timeout_ms", timeout},
    });
  }

  graph_t graph_;
  std::unordered_map<task_id, std::shared_ptr<task_base>> tasks_;
  zethamem::Table metadata_;
};

class scheduler {
public:
  explicit scheduler(std::size_t workers = std::max<std::size_t>(1, std::thread::hardware_concurrency()))
      : workers_(std::max<std::size_t>(1, workers)), deques_(workers_) {}

  void push_ready(const std::shared_ptr<task_base>& t) {
    const auto idx = t->id() % workers_;
    std::lock_guard<std::mutex> lock(deques_[idx].m);
    const auto priority_index = std::clamp(static_cast<int>(t->metadata().prio), 0, 4);
    deques_[idx].queues[priority_index].push_back(t);
  }

  std::shared_ptr<task_base> pop_local(std::size_t i) {
    std::lock_guard<std::mutex> lock(deques_[i].m);
    for (auto& queue : deques_[i].queues) {
      if (queue.empty()) continue;
      auto t = std::move(queue.back());
      queue.pop_back();
      return t;
    }
    return {};
  }

  std::shared_ptr<task_base> steal_fifo(std::size_t thief) {
    for (std::size_t i = 0; i < workers_; ++i) {
      if (i == thief) continue;
      std::lock_guard<std::mutex> lock(deques_[i].m);
      for (auto& queue : deques_[i].queues) {
        if (queue.empty()) continue;
        auto t = std::move(queue.front());
        queue.pop_front();
        return t;
      }
    }
    return {};
  }

  std::size_t workers() const noexcept { return workers_; }

private:
  struct worker_deque {
    std::mutex m;
    std::array<std::deque<std::shared_ptr<task_base>>, 5> queues;
  };
  std::size_t workers_;
  std::vector<worker_deque> deques_;
};

class execution_context {
public:
  explicit execution_context(task_graph g,
                             std::size_t workers = std::max<std::size_t>(1, std::thread::hardware_concurrency()))
      : graph_(std::move(g)), workers_(std::max<std::size_t>(1, workers)) {}

  void enable_monitoring(std::string_view id = {}) {
    std::lock_guard run_lock(run_mutex_);
    if (monitor_) throw scheduling_error("monitoring is already enabled");
    auto publisher = std::make_unique<monitor_detail::publisher>(
        id.empty() ? "tf_" + std::to_string(::getpid()) : std::string(id));
    publisher->write(snapshot(false));
    monitor_ = std::move(publisher);
  }

  void run_all() {
    std::lock_guard run_lock(run_mutex_);
    const auto order = graph_.schedule();
    if (order.empty()) {
      if (monitor_) monitor_->write(snapshot(true));
      return;
    }

    std::exception_ptr monitor_error;
    std::jthread monitor_thread;
    if (monitor_) {
      monitor_thread = std::jthread([&](std::stop_token stop) {
        std::mutex mutex;
        std::unique_lock lock(mutex);
        std::condition_variable_any refresh;
        try {
          while (!stop.stop_requested()) {
            monitor_->write(snapshot(false));
            refresh.wait_for(lock, stop, std::chrono::milliseconds(100), [] { return false; });
          }
        } catch (...) {
          monitor_error = std::current_exception();
        }
      });
    }
    const auto& tasks = graph_.tasks();
    scheduler sched(std::min(workers_, order.size()));
    struct dependency_state {
      std::size_t remaining;
      std::vector<task_id> successors;
      bool blocked = false;
    };
    std::unordered_map<task_id, dependency_state> dependencies;

    for (auto id : order) {
      auto count = graph_.graph().pred(id).size();
      dependencies.emplace(id, dependency_state{count, graph_.graph().succ(id)});
      if (count == 0) {
        auto task = tasks.at(id);
        task->mark_ready();
        sched.push_ready(task);
      }
    }

    std::size_t remaining = order.size();
    std::mutex mutex;
    std::condition_variable_any ready;
    std::vector<std::jthread> pool;
    pool.reserve(sched.workers());
    for (std::size_t i = 0; i < sched.workers(); ++i) {
      pool.emplace_back([&, i](std::stop_token stop) {
        std::unique_lock lock(mutex);
        while (remaining != 0 && !stop.stop_requested()) {
          std::shared_ptr<task_base> task;
          ready.wait(lock, stop, [&] {
            if (remaining == 0 || stop.stop_requested()) return true;
            task = sched.pop_local(i);
            if (!task) task = sched.steal_fifo(i);
            return !!task;
          });
          if (!task) return;

          lock.unlock();
          task->run();
          lock.lock();

          for (auto id : dependencies.at(task->id()).successors) {
            auto& successor = dependencies.at(id);
            successor.blocked |= task->state() != task_state::completed;
            if (--successor.remaining == 0) {
              const auto& next = tasks.at(id);
              if (successor.blocked) next->cancel();
              else next->mark_ready();
              sched.push_ready(next);
            }
          }
          --remaining;
          ready.notify_all();
        }
      });
    }

    for (auto& worker : pool) worker.join();
    if (monitor_thread.joinable()) {
      monitor_thread.request_stop();
      monitor_thread.join();
      if (monitor_error) std::rethrow_exception(monitor_error);
      monitor_->write(snapshot(true));
    }
  }

  zethamem::Value wait(task_id id) const {
    auto it = graph_.tasks().find(id);
    if (it == graph_.tasks().end()) throw task_error("unknown task id");
    return it->second->wait();
  }

private:
  monitor_detail::snapshot snapshot(bool finished) const {
    monitor_detail::snapshot data{::getpid(), finished, {}};
    data.tasks.reserve(graph_.tasks().size());
    for (const auto& [id, task] : graph_.tasks())
      data.tasks.push_back({id, static_cast<unsigned>(task->state()), task->metadata().name});
    return data;
  }

  task_graph graph_;
  std::size_t workers_;
  std::mutex run_mutex_;
  std::unique_ptr<monitor_detail::publisher> monitor_;
};

} // namespace polyflow

#endif
