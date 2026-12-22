#ifndef FIRESTONE_LIBSYNTH_DATASTRUCTURESYNTH_HPP
#define FIRESTONE_LIBSYNTH_DATASTRUCTURESYNTH_HPP

#include "common.hpp"
#include <limits>

namespace libstone::firestone::synth::structures
{
// Choose a representation by minimizing total workload cost under a space cap.
// cost(rep, operation) returns optional<size_t>, absent for unsupported operations.
// Overflow is reported instead of allowing a wrapped score to win.
template<class Rep, class Op, class Space, class Cost>
Outcome<Rep>
select (const std::vector<Rep>& options, const std::vector<Op>& workload,
        std::size_t capacity, Space space, Cost cost, Budget budget)
{
  using Result = Rep;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  std::optional<Rep> best;
  std::size_t score = 0;
  for (const auto& rep : options) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
    if (static_cast<std::size_t> (space (rep)) > capacity) continue;
    std::size_t total = 0;
    bool valid = true;
    for (const auto& op : workload) {
      if (!m.consume (Tick::Work)) return stop ("work limit");
      auto value = cost (rep, op);
      if (!value) { valid = false; break; }
      if (*value > std::numeric_limits<std::size_t>::max () - total) {
        m.mark (SearchStatus::Error);
        return stop ("workload cost overflow");
      }
      total += *value;
    }
    if (valid && (!best || total < score)) { best = rep; score = total; }
  }
  if (!best) return stop ("no feasible representation");
  return make_outcome (m, std::optional<Result> { std::move (*best) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::structures
#endif
