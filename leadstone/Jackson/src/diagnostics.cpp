#include "dombuild/diagnostics.h"
#include <iostream>
#include <iomanip>
#include <cstdlib>
#include <cstring>

namespace dombuild {

DiagnosticEngine::~DiagnosticEngine() {
    clear();
}

void DiagnosticEngine::emit(dombuild_severity_t severity, const std::string &code,
                             const std::string &message, const SourceLocation &loc) {
    dombuild_diagnostic_t diag;
    diag.code = strdup(code.c_str());
    diag.message = strdup(message.c_str());
    diag.source_file = strdup(loc.file.c_str());
    diag.line = loc.line;
    diag.column = loc.column;
    diag.severity = severity;
    diag.target_name = strdup(current_target_.c_str());
    diag.action_name = strdup(current_action_.c_str());
    diag.cause = strdup(current_cause_.c_str());
    diag.path = strdup(current_path_.c_str());
    diag.suggestion = strdup(current_suggestion_.c_str());

    diagnostics_.push_back(diag);

    current_target_.clear();
    current_action_.clear();
    current_cause_.clear();
    current_path_.clear();
    current_suggestion_.clear();
}

void DiagnosticEngine::error(const std::string &code, const std::string &message,
                              const SourceLocation &loc) {
    emit(DOMBUILD_SEVERITY_ERROR, code, message, loc);
}

void DiagnosticEngine::warning(const std::string &code, const std::string &message,
                                const SourceLocation &loc) {
    emit(DOMBUILD_SEVERITY_WARNING, code, message, loc);
}

void DiagnosticEngine::info(const std::string &code, const std::string &message,
                             const SourceLocation &loc) {
    emit(DOMBUILD_SEVERITY_INFO, code, message, loc);
}

void DiagnosticEngine::add_suggestion(const std::string &suggestion) {
    current_suggestion_ = suggestion;
}

void DiagnosticEngine::set_target(const std::string &target) {
    current_target_ = target;
}

void DiagnosticEngine::set_action(const std::string &action) {
    current_action_ = action;
}

void DiagnosticEngine::set_cause(const std::string &cause) {
    current_cause_ = cause;
}

void DiagnosticEngine::set_path(const std::string &path) {
    current_path_ = path;
}

bool DiagnosticEngine::has_errors() const {
    for (const auto &d : diagnostics_) {
        if (d.severity >= DOMBUILD_SEVERITY_ERROR) return true;
    }
    return false;
}

void DiagnosticEngine::clear() {
    for (auto &d : diagnostics_) {
        free(d.code);
        free(d.message);
        free(d.source_file);
        free(d.target_name);
        free(d.action_name);
        free(d.cause);
        free(d.path);
        free(d.suggestion);
    }
    diagnostics_.clear();
}

void DiagnosticEngine::append(const DiagnosticEngine &other) {
    for (const auto &d : other.diagnostics()) {
        current_target_ = d.target_name;
        current_action_ = d.action_name;
        current_cause_ = d.cause;
        current_path_ = d.path;
        current_suggestion_ = d.suggestion;
        emit(d.severity, d.code, d.message, {d.source_file, d.line, d.column});
    }
}

std::string DiagnosticEngine::format_diagnostic(const dombuild_diagnostic_t &diag) const {
    std::ostringstream oss;
    const char *sev_str = "info";
    switch (diag.severity) {
        case DOMBUILD_SEVERITY_INFO: sev_str = "info"; break;
        case DOMBUILD_SEVERITY_WARNING: sev_str = "warning"; break;
        case DOMBUILD_SEVERITY_ERROR: sev_str = "error"; break;
        case DOMBUILD_SEVERITY_CRITICAL: sev_str = "critical"; break;
    }

    oss << sev_str << "[" << (diag.code ? diag.code : "DBLD")
        << "]: " << (diag.message ? diag.message : "") << "\n";
    if (diag.source_file && diag.source_file[0]) {
        oss << "  --> " << diag.source_file << ":" << diag.line << ":" << diag.column << "\n";
    }
    if (diag.target_name && diag.target_name[0]) {
        oss << "  target: " << diag.target_name << "\n";
    }
    if (diag.action_name && diag.action_name[0]) {
        oss << "  action: " << diag.action_name << "\n";
    }
    if (diag.cause && diag.cause[0]) {
        oss << "  cause: " << diag.cause << "\n";
    }
    if (diag.path && diag.path[0]) {
        oss << "  path: " << diag.path << "\n";
    }
    if (diag.suggestion && diag.suggestion[0]) {
        oss << "  suggestion: " << diag.suggestion << "\n";
    }
    return oss.str();
}

std::string DiagnosticEngine::format_all() const {
    std::ostringstream oss;
    for (const auto &d : diagnostics_) {
        oss << format_diagnostic(d);
    }
    return oss.str();
}

} // namespace dombuild
