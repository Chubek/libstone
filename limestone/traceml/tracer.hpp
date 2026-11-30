#pragma once

#include "cesk_theta.hpp"
#include "trace_ir.hpp"

namespace limestone::traceml::trace_ir {

struct RecorderOptions {
  size_t hot_threshold = 3;
  size_t max_trace_length = 256;
  size_t max_traces = 64;
  size_t max_headers = 128;
};

// Feed committed CESK observations from one tape/invocation (including its
// prebound replay). Counts backward arrivals, rather than arbitrary visits.
// An abandoned path backs off before retrying. The cache stores one structured
// path per header; guard failures return to the caller for interpretation.
class TraceRecorder {
public:
  explicit TraceRecorder(RecorderOptions = {});
  void observe(const cesk_theta::StepObservation&);
  std::span<const Trace> traces() const { return traces_; }
  size_t abandoned_recordings() const { return abandoned_; }

private:
  struct Candidate {
    size_t hits = 0, threshold = 0, last_seen = 0;
  };
  struct Recording {
    size_t header;
    std::vector<cesk_theta::StepObservation> steps;
    std::unordered_set<size_t> visited;
  };

  RecorderOptions options_;
  std::vector<Trace> traces_;
  std::unordered_set<size_t> published_;
  std::unordered_map<size_t, Candidate> candidates_;
  std::optional<Recording> recording_;
  size_t arrivals_ = 0, abandoned_ = 0;
};

} // namespace limestone::traceml::trace_ir
