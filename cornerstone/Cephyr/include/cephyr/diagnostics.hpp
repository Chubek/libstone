#pragma once

#include <cstddef>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cephyr {

// A zero coordinate is unknown. A column is meaningful only when line is nonzero.
struct Location {
    std::string file;
    unsigned line = 0;
    unsigned column = 0;
};

// A note or fix-it attached to a primary diagnostic. Notes are rendered after
// the primary message; fix-its carry a replacement for the exact source range.
struct Note {
    std::string code;
    std::string message;
    Location where;
};

struct FixIt {
    Location where;
    std::string replacement;
};

enum class Severity { Note, Warning, Error };

// One retained diagnostic. Records are copied by value so callers can inspect
// the diagnostics without invalidating the collector.
struct DiagnosticRecord {
    std::string code;
    std::string message;
    Location where;
    Severity severity = Severity::Error;
    std::vector<Note> notes;
    std::optional<FixIt> fix;
};

// Stage-local diagnostic collector. Instances are not internally synchronized.
class Diagnostics {
  public:
    explicit Diagnostics(bool warnings_as_errors = false);

    void error(std::string_view code, std::string_view message, Location where = {});
    void warning(std::string_view code, std::string_view message, Location where = {});
    void note(std::string_view code, std::string_view message, Location where = {});

    // Extended form: attach secondary notes and an optional fix-it. The
    // primary diagnostic is unchanged for existing callers.
    void error(std::string_view code, std::string_view message, Location where,
               std::vector<Note> notes, std::optional<FixIt> fix = std::nullopt);
    void warning(std::string_view code, std::string_view message, Location where,
                 std::vector<Note> notes, std::optional<FixIt> fix = std::nullopt);

    // Includes warnings when warnings_as_errors() is enabled.
    [[nodiscard]] std::size_t error_count() const noexcept;
    [[nodiscard]] bool failed() const noexcept { return error_count() != 0; }
    [[nodiscard]] std::size_t size() const noexcept { return records_.size(); }
    [[nodiscard]] bool empty() const noexcept { return records_.empty(); }
    [[nodiscard]] const std::vector<DiagnosticRecord> &records() const noexcept {
        return records_;
    }

    // Promotion applies to all retained warnings, including warnings emitted earlier.
    void set_warnings_as_errors(bool enabled) noexcept;
    [[nodiscard]] bool warnings_as_errors() const noexcept;

    // sarif=false emits one compiler-style diagnostic per line. sarif=true emits
    // one complete SARIF 2.1.0 document. json=true emits a stable, standalone
    // array of diagnostic objects suitable for the HIR tool and editors.
    void render(std::ostream &out, bool sarif = false) const;
    void render_json(std::ostream &out) const;

  private:
    void emit(Severity severity, std::string_view code, std::string_view message,
              Location where, std::vector<Note> notes, std::optional<FixIt> fix);

    std::vector<DiagnosticRecord> records_;
    bool warnings_as_errors_ = false;
};

} // namespace cephyr
