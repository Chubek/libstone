#ifdef NDEBUG
#undef NDEBUG
#endif

#include <cassert>
#include <chrono>
#include <latch>
#include <thread>

#include "Polyflow.hpp"
#include "Polyexec.hpp"

int main(int argc, char** argv) {
  using namespace polyflow;
  using namespace std::chrono_literals;

  task_graph g;

  auto t1 = std::make_shared<task_base>(1, task_metadata{"seed", priority::high, std::nullopt},
    [](cancellation_token&) -> zethamem::Value { return std::int64_t{5}; });

  auto t2 = std::make_shared<task_base>(2, task_metadata{"double", priority::normal, std::nullopt},
    [](cancellation_token&) -> zethamem::Value { return std::int64_t{10}; });
  t2->add_dependency(1);

  auto t3 = t2->then(3, task_metadata{"plus1", priority::normal, std::nullopt},
    [](const zethamem::Value& in, cancellation_token&) -> zethamem::Value {
      return std::get<std::int64_t>(in) + 1;
    });

  g.add_task(t1);
  g.add_task(t2);
  g.add_task(t3);

  auto order = g.schedule();
  assert(order.size() == 3);

  execution_context ctx(std::move(g), 2);
  ctx.run_all();

  auto v3 = ctx.wait(3);
  assert(std::get<std::int64_t>(v3) == 11);

  auto t4 = std::make_shared<task_base>(4, task_metadata{"cancelled", priority::low, std::nullopt},
    [](cancellation_token& tok) -> zethamem::Value {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      if (tok.is_cancelled()) throw task_error("cancelled");
      return std::int64_t{1};
    });
  t4->cancel();
  assert(t4->state() == task_state::cancelled);

  unsigned independent_runs = 0;
  auto success = [](cancellation_token&) -> zethamem::Value { return std::int64_t{1}; };
  task_graph failed;
  auto first = std::make_shared<task_base>(1, task_metadata{"first"},
      [](cancellation_token&) -> zethamem::Value { throw task_error("first failed"); });
  auto second = std::make_shared<task_base>(2, task_metadata{"second"}, success);
  second->cancel();
  auto join = std::make_shared<task_base>(3, task_metadata{"join"}, success);
  join->add_dependency(1);
  join->add_dependency(1);
  join->add_dependency(2);
  auto tail = std::make_shared<task_base>(4, task_metadata{"tail"}, success);
  auto independent = std::make_shared<task_base>(5, task_metadata{"independent"},
      [&](cancellation_token& token) { ++independent_runs; return success(token); });
  for (const auto& task : {tail, join, first, second, independent}) failed.add_task(task);
  failed.add_dependency(3, 4);
  execution_context failed_ctx(std::move(failed), 4);
  failed_ctx.run_all();
  failed_ctx.run_all();
  assert(first->state() == task_state::failed);
  assert(join->state() == task_state::cancelled);
  assert(tail->state() == task_state::cancelled);
  assert(independent_runs == 1);
  try {
    failed_ctx.wait(1);
    assert(false);
  } catch (const task_error& error) {
    assert(std::string_view(error.what()) == "first failed");
  }

  task_graph invalid;
  invalid.add_task(t2); // Its predecessor was never registered in this graph.
  try {
    invalid.schedule();
    assert(false);
  } catch (const scheduling_error&) {}
  invalid.add_task(t1);
  try {
    invalid.add_task(t1);
    assert(false);
  } catch (const scheduling_error&) {}
  invalid.add_dependency(2, 1);
  assert(invalid.has_cycle());
  try {
    invalid.schedule();
    assert(false);
  } catch (const scheduling_error&) {}

  std::latch started(1);
  std::latch release(1);
  auto cancellable = std::make_shared<task_base>(6, task_metadata{"cancellable"},
      [&](cancellation_token& token) {
        started.count_down();
        release.wait();
        return success(token);
      });
  auto timed = std::make_shared<task_base>(7, task_metadata{"timed", priority::normal, 20ms},
      [&](cancellation_token& token) {
        while (!token.is_cancelled()) std::this_thread::sleep_for(1ms);
        return success(token);
      });
  task_graph observed;
  observed.add_task(cancellable);
  observed.add_task(timed);
  observed.add_dependency(6, 7);
  execution_context monitored(std::move(observed), 0);
  const auto id = "test_" + std::to_string(::getpid());
  monitored.enable_monitoring(id);
  std::jthread worker([&] { monitored.run_all(); });
  started.wait();
  if (argc > 1) {
    const auto list = polyexec::run_command_checked(argv[1], {"--discover"});
    assert(list.is_success() && list.stdout_data.find(id) != std::string::npos);
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    bool live = false;
    while (!live && std::chrono::steady_clock::now() < deadline) {
      const auto view = polyexec::run_command_checked(argv[1], {"--id", id});
      live = view.is_success() && view.stdout_data.find("Running=1") != std::string::npos;
      if (!live) std::this_thread::sleep_for(10ms);
    }
    assert(live);
  }
  cancellable->cancel();
  release.count_down();
  worker.join();
  assert(!cancellable->try_get());
  assert(timed->state() == task_state::cancelled);
  if (argc > 1) {
    const auto view = polyexec::run_command_checked(argv[1], {"--id", id});
    assert(view.is_success());
    assert(view.stdout_data.find("Cancelled=2") != std::string::npos);
    assert(view.stdout_data.find("Finished") != std::string::npos);
  }

  auto timeout = std::make_shared<task_base>(8, task_metadata{"timeout", priority::normal, 20ms},
      [&](cancellation_token& token) {
        while (!token.is_cancelled()) std::this_thread::sleep_for(1ms);
        return success(token);
      });
  timeout->run();
  assert(timeout->state() == task_state::failed);
  auto query = grafitt::queryfitt::parse_text("match in \"g\" { }");
  assert(query.has_value());
  assert(!grafitt::queryfitt::parse_text("not a query"));

  return 0;
}
