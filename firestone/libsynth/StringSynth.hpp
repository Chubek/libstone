#ifndef FIRESTONE_LIBSYNTH_STRINGSYNTH_HPP
#define FIRESTONE_LIBSYNTH_STRINGSYNTH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::strings
{
// Learn a shortest concatenation of literals and fixed-position input slices.
// Each atom emits the same number of bytes on every row. Dynamic programming
// retains a single cheapest prefix per output offset. Empty input sets are invalid.
struct Atom {
  std::size_t offset, length;
  std::optional<std::string> literal;
};

inline Outcome<std::vector<Atom>>
infer (const std::vector<std::pair<std::string, std::string>>& rows,
       const std::vector<Atom>& atoms, Budget budget)
{
  using Result = std::vector<Atom>;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  if (rows.empty ()) {
    m.mark (SearchStatus::Error);
    return stop ("examples required");
  }
  auto length = rows.front ().second.size ();
  for (const auto& row : rows) {
    if (!m.consume (Tick::Work)) return stop ("work limit");
    if (row.second.size () != length) return stop ("unequal output lengths");
  }
  struct Path { std::size_t cost, atom, prev; };
  std::vector<std::optional<Path>> best {Path {0, 0, 0}};
  for (std::size_t i = 0; i < length; ++i) {
    if (!m.consume (Tick::Step)) return stop ("step limit");
    if (i >= best.size ()) break;
    if (!best[i]) continue;
    for (std::size_t j = 0; j < atoms.size (); ++j) {
      if (!m.consume (Tick::Candidate)) return stop ("candidate limit");
      const auto& a = atoms[j];
      auto n = a.literal ? a.literal->size () : a.length;
      if (!n || n > length - i) continue;
      bool fits = true;
      for (const auto& [in, out] : rows) {
        if (!m.consume (Tick::Work, n)) return stop ("comparison limit");
        if (!a.literal && (a.offset > in.size () || n > in.size () - a.offset)) {
          fits = false;
          break;
        }
        auto part = a.literal ? std::string_view (*a.literal)
                              : std::string_view (in).substr (a.offset, n);
        if (part != std::string_view (out).substr (i, n)) { fits = false; break; }
      }
      if (!fits) continue;
      if (best.size () <= i + n) best.resize (i + n + 1);
      auto& dest = best[i + n];
      if (!dest || dest->cost > best[i]->cost + 1)
        dest = Path {best[i]->cost + 1, j, i};
    }
  }
  if (best.size () <= length || !best[length]) return stop ("unreachable output");
  Result program;
  for (auto i = length; i; i = best[i]->prev)
    program.push_back (atoms[best[i]->atom]);
  std::reverse (program.begin (), program.end ());
  return make_outcome (m, std::optional<Result> { std::move (program) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::strings
#endif
