#ifndef FIRESTONE_LIBSYNTH_SKETCH_HPP
#define FIRESTONE_LIBSYNTH_SKETCH_HPP

#include "common.hpp"

namespace libstone::firestone::synth::sketch
{
// One domain per distinct hole. Repeated occurrences share one binding.
// compatible checks the type and scope at a site. build receives the bindings
// in domain order and returns an optional completed program.
template<class T> struct Hole {
  T type;
  std::vector<std::size_t> sites;
};

template<class Program, class Type, class Value, class Compatible,
         class Build, class Accept>
Outcome<Program>
fill (const std::vector<Hole<Type>>& holes,
      const std::vector<std::vector<Value>>& domains,
      Compatible compatible, Build build, Accept accept, Budget budget)
{
  using Result = Program;
  auto m = make_meter (budget);
  auto stop = [&] (std::string reason) {
    return make_empty_outcome<Result> (m, Evidence::None, std::move (reason));
  };
  if (holes.size () != domains.size ()) {
    m.mark (SearchStatus::Error);
    return stop ("missing hole domain");
  }
  std::optional<Program> answer;
  detail::product<Value> (m, holes.size (),
    [&] (std::size_t i) -> const auto& { return domains[i]; },
    [&] (std::span<const Value> values) {
      if (!m.consume (Tick::Candidate)) return false;
      for (std::size_t i = 0; i < values.size (); ++i)
        for (auto site : holes[i].sites) {
          if (!m.consume (Tick::Work)) return false;
          if (!compatible (site, holes[i].type, values[i])) return true;
        }
      auto program = build (values);
      if (!program || !accept (*program)) return true;
      answer = std::move (program);
      return false;
    });
  if (!answer) return stop ("no compatible completion");
  return make_outcome (m, std::optional<Result> { std::move (*answer) },
                         Evidence::Bounded, "accepted within supplied domain");
}
} // namespace libstone::firestone::synth::sketch
#endif
