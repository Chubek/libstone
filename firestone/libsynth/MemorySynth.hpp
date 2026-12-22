#ifndef FIRESTONE_LIBSYNTH_MEMORYSYNTH_HPP
#define FIRESTONE_LIBSYNTH_MEMORYSYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::memory
{
// Allocate contiguous byte ranges from candidate offsets under a capacity.
// Each request is {size, alignment, begin, end} with half-open lifetime.
// Disjoint lifetimes may reuse space. Zero-sized allocations occupy no bytes.
template<class Request>
Outcome<std::vector<std::size_t>>
synthesize (const std::vector<Request>& requests, std::size_t capacity,
            const std::vector<std::vector<std::size_t>>& domains, Budget budget)
{
  using Result = std::vector<std::size_t>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  std::optional<Result> answer;
  if (requests.size () != domains.size ()) {
    m.mark (SearchStatus::Error);
    return stop ("one offset domain required per request");
  }
  for (const auto& r : requests) {
    if (!m.consume (Tick::Work)) return stop ("work limit");
    if (!r.alignment || r.begin > r.end) {
      m.mark (SearchStatus::Error);
      return stop ("invalid lifetime or alignment");
    }
  }
  detail::product<std::size_t> (m, domains.size (),
    [&] (std::size_t i) -> const auto& { return domains[i]; },
    [&] (std::span<const std::size_t> choice) {
      if (!m.consume (Tick::Candidate)) return false;
      for (std::size_t i = 0; i < choice.size (); ++i) {
        if (!m.consume (Tick::Work)) return false;
        const auto& r = requests[i];
        if (choice[i] % r.alignment || choice[i] > capacity
            || r.size > capacity - choice[i]) return true;
        for (std::size_t j = 0; j < i; ++j) {
          if (!m.consume (Tick::Work)) return false;
          const auto& s = requests[j];
          if (std::max (r.begin, s.begin) < std::min (r.end, s.end)
              && std::max (choice[i], choice[j])
                 < std::min (choice[i] + r.size, choice[j] + s.size))
            return true;
        }
      }
      answer.emplace (choice.begin (), choice.end ());
      return false;
    });
  if (!answer) return stop ("no solution in supplied domains");
  return make_outcome (m, std::optional<Result> { std::move (*answer) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::memory
#endif
