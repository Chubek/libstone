#ifndef FIRESTONE_LIBSYNTH_BITVECTORSYNTH_HPP
#define FIRESTONE_LIBSYNTH_BITVECTORSYNTH_HPP

#include "common.hpp"
#include <concepts>

namespace libstone::firestone::synth::bitvectors
{
// Infer y = (x & mask) ^ bias for unsigned machine words. Bits that
// never vary use constant outputs. Reject rows requiring another operation.
template<std::unsigned_integral Word> struct Transform {
  Word mask, bias;
  Word operator() (Word x) const { return (x & mask) ^ bias; }
};

template<std::unsigned_integral Word>
Outcome<Transform<Word>>
infer (const std::vector<std::pair<Word, Word>>& rows, Budget budget)
{
  using Result = Transform<Word>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  if (!m.consume (Tick::Step)) return stop ("step limit");
  if (rows.empty ()) {
    m.mark (SearchStatus::Error);
    return stop ("examples required");
  }
  auto [x, y] = rows.front ();
  Word mask = 0;
  for (const auto& row : rows) {
    if (!m.consume (Tick::Work)) return stop ("work limit");
    mask |= row.second ^ y;
  }
  if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
  Result transform {mask, static_cast<Word> ((x & mask) ^ y)};
  for (const auto& row : rows) {
    if (!m.consume (Tick::Work)) return stop ("work limit");
    if (transform (row.first) != row.second) return stop ("inconsistent bit behavior");
  }
  return make_outcome (m, std::optional<Result> { transform },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::bitvectors
#endif
