#pragma once
#include "Info.hpp"
#include <vector>

namespace firestone::diag {
enum class EventKind { Note, Branch, Call, Return, Value, Failure };
struct PathEvent {
    EventKind kind = EventKind::Note;
    Info detail;
    bool operator==(const PathEvent& other) const { return kind == other.kind && detail == other.detail; }
};
using DiagnosticPath = std::vector<PathEvent>;
} // namespace firestone::diag
