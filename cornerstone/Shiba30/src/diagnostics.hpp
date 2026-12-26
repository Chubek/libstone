#pragma once
#include "shiba30_diag.h"
#include <firestone/libdiag/DiagnosticEngine.hpp>
#include <firestone/libdiag/SourceManager.hpp>
#include <string>
#include <map>
#include <optional>
#include <vector>

class ShibaDiagnostics {
public:
    using Span = std::pair<size_t,size_t>;
    ShibaDiagnostics();
    void reset(std::string file, std::string original);
    void clear_reports() noexcept;
    void clear_semantic_reports();
    bool report(const std::string& code, sh_diag_severity severity, const std::string& message,
                std::optional<Span> span={}, std::string logical_file={}, size_t logical_line=0, bool semantic=false, const sh_diag_details* details=nullptr) noexcept;
    bool has_errors() const noexcept { return hard_error_; }
    const std::string& last_error() const noexcept { return last_error_; }
    const firestone::diag::SourceManager& sources() const noexcept { return sources_; }
    const firestone::diag::DiagnosticEngine& engine() const noexcept { return engine_; }
    const std::string& file() const noexcept { return file_; }
    bool at(size_t index, sh_diag_record& out) const;
    bool render(size_t index, sh_diag_format format, std::string& out) const;
    bool register_descriptor(const sh_diag_descriptor& descriptor);
    size_t catalog_count() const noexcept { return catalog_.size(); }
    bool catalog_at(size_t index, sh_diag_descriptor& out) const;
    bool catalog_find(const std::string& code, sh_diag_descriptor& out) const;
    bool set_consumer(sh_diag_consumer fn, void* user) noexcept;
    bool register_message(std::string locale,std::string code,std::string text);
    bool set_locale(std::string locale);
    std::optional<std::string> expand_message(const std::string& code,const std::vector<std::string>& arguments) const;
    bool set_policy(const sh_diag_policy&);
    sh_diag_policy policy() const;
    bool notifying() const noexcept { return notifying_; }
private:
    struct Logical { std::string file; size_t line; bool semantic; };
    firestone::diag::SourceManager sources_;
    firestone::diag::DiagnosticEngine engine_;
    std::map<std::string,firestone::diag::DiagnosticDescriptor> catalog_;
    std::vector<Logical> logical_;
    std::string file_, last_error_, locale_="en";
    std::map<std::pair<std::string,std::string>,std::string> messages_;
    std::map<std::pair<std::string,bool>,std::pair<size_t,std::string>> hard_errors_;
    size_t error_sequence_=0;
    sh_diag_consumer consumer_=nullptr;
    void* user_=nullptr;
    bool notifying_=false, hard_error_=false;
};
