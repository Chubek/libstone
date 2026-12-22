#ifndef FIRESTONE_LIBSYNTH_CONTROLFLOWSYNTH_HPP
#define FIRESTONE_LIBSYNTH_CONTROLFLOWSYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::control_flow
{
// Factor an if/else search by partitioning rows first. Each arm is chosen
// independently from block indices. Empty partitions allow any block.
struct Branch { std::size_t predicate, yes, no; };

template<class Row, class Test, class Matches>
Outcome<Branch>
branch (const std::vector<Row>& rows, std::size_t predicates,
        std::size_t blocks, Test test, Matches matches, Budget budget)
{
  using Result = Branch;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  for (std::size_t p = 0; p < predicates; ++p) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    std::vector<std::size_t> arms[2];
    for (std::size_t i = 0; i < rows.size (); ++i) {
      if (!m.consume (Tick::Work)) return stop ("work limit");
      arms[bool (test (p, rows[i]))].push_back (i);
    }
    std::size_t chosen[2] = {blocks, blocks};
    for (int side : {0, 1})
      for (std::size_t b = 0; b < blocks; ++b) {
        if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
        bool ok = true;
        for (auto i : arms[side]) {
          if (!m.consume (Tick::Work)) return stop ("work limit");
          if (!matches (b, rows[i])) { ok = false; break; }
        }
        if (ok) { chosen[side] = b; break; }
      }
    if (chosen[0] != blocks && chosen[1] != blocks) {
      return make_outcome (m, std::optional<Result> { Branch {p, chosen[1], chosen[0]} },
                         Evidence::Bounded, "accepted within supplied domain");
    }
  }
  return stop ("no branch fits rows");
}
} // namespace libstone::firestone::synth::control_flow
#endif
