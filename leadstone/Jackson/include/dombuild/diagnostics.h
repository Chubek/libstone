#ifndef DOMBUILD_DIAGNOSTICS_H
#define DOMBUILD_DIAGNOSTICS_H

#include "dombuild.h"
#include "dombuild/types.h"
#include <string>
#include <vector>
#include <sstream>

namespace dombuild {

class DiagnosticEngine {
public:
    DiagnosticEngine() = default;
    ~DiagnosticEngine();

    void error(const std::string &code, const std::string &message,
               const SourceLocation &loc = {});
    void warning(const std::string &code, const std::string &message,
                 const SourceLocation &loc = {});
    void info(const std::string &code, const std::string &message,
              const SourceLocation &loc = {});

    void add_suggestion(const std::string &suggestion);
    void set_target(const std::string &target);
    void set_action(const std::string &action);
    void set_cause(const std::string &cause);
    void set_path(const std::string &path);

    const std::vector<dombuild_diagnostic_t> &diagnostics() const { return diagnostics_; }
    int count() const { return static_cast<int>(diagnostics_.size()); }
    bool has_errors() const;
    void clear();
    void append(const DiagnosticEngine &other);

    std::string format_diagnostic(const dombuild_diagnostic_t &diag) const;
    std::string format_all() const;

private:
    std::vector<dombuild_diagnostic_t> diagnostics_;
    std::string current_target_;
    std::string current_action_;
    std::string current_cause_;
    std::string current_path_;
    std::string current_suggestion_;

    void emit(dombuild_severity_t severity, const std::string &code,
              const std::string &message, const SourceLocation &loc);
};

} // namespace dombuild

#endif // DOMBUILD_DIAGNOSTICS_H
