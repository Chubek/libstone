#pragma once
#include <shiba30/sdk.hpp>
#include <shiba30_diag.h>
#include <optional>

namespace shiba30 {
struct diagnostic_record {
    string code,message,file,logical_file;
    sh_diag_severity level=SH_DIAG_INFO;
    std::optional<std::pair<size_t,size_t>> span;
    size_t line=0,byte_column=0,logical_line=0;
};
struct diagnostic_descriptor {
    string code,title,category,documentation;
    sh_diag_severity level=SH_DIAG_INFO;
};
// Non-owning view of a context. Records are copied so they can be retained
// independently of subsequent compiler runs. Native consumers remain borrowed.
class diagnostic_engine {
    sh_context* context_;
    static int append(void* target,const void* bytes,size_t count) noexcept {
        try { static_cast<string*>(target)->append(static_cast<const char*>(bytes),count);return 1; }
        catch(...) {return 0;}
    }
public:
    explicit diagnostic_engine(sh_context* context):context_(context){if(!context_)throw error("null Shiba30 context");}
    size_t size() const { return sh_diag_count(context_); }
    bool has_errors() const { return sh_diag_has_errors(context_)!=0; }
    diagnostic_record at(size_t index) const {
        sh_diag_record r{};if(!sh_diag_at(context_,index,&r))throw error("diagnostic not found");
        diagnostic_record out;out.code=r.code;out.message=r.message;out.level=r.severity;
        if(r.has_span){out.file=r.file;out.span={{r.begin,r.end}};out.line=r.line;out.byte_column=r.byte_column;}
        if(r.logical_file)out.logical_file=r.logical_file;
        out.logical_line=r.logical_line;return out;
    }
    std::vector<diagnostic_record> records() const {
        std::vector<diagnostic_record> out;out.reserve(size());
        for(size_t i=0;i<size();++i)out.push_back(at(i));
        return out;
    }
    string render(size_t index,sh_diag_format format=SH_DIAG_TEXT) const {
        string result;if(!sh_diag_render(context_,index,format,append,&result))throw error("diagnostic rendering failed");return result;
    }
    void register_descriptor(const diagnostic_descriptor& d) {
        sh_diag_descriptor native{d.code.c_str(),d.title.c_str(),d.category.c_str(),d.documentation.c_str(),d.level};
        if(!sh_diag_register(context_,&native))throw error("diagnostic registration failed");
    }
    std::vector<diagnostic_descriptor> catalog() const {
        std::vector<diagnostic_descriptor> result;
        for(size_t i=0;i<sh_diag_catalog_count(context_);++i){sh_diag_descriptor d{};
            if(!sh_diag_catalog_at(context_,i,&d))throw error("diagnostic catalog read failed");
            result.push_back({d.code,d.title,d.category,d.documentation,d.severity});}
        return result;
    }
    void message(const string& code,const string& text,const string& locale="en") {
        if(!sh_diag_message(context_,locale.c_str(),code.c_str(),text.c_str()))throw error("diagnostic message registration failed");
    }
    void locale(const string& name) {
        if(!sh_diag_set_locale(context_,name.c_str()))throw error("diagnostic locale failed");
    }
    sh_diag_policy policy() const {sh_diag_policy p{};if(!sh_diag_get_policy(context_,&p))throw error("diagnostic policy unavailable");return p;}
    void policy(const sh_diag_policy& p){if(!sh_diag_set_policy(context_,&p))throw error("diagnostic policy failed");}
    void report_message(const string& code,const std::vector<string>& arguments,
                        std::optional<std::pair<size_t,size_t>> span={},const string& logical_file={},size_t logical_line=0){
        std::vector<const char*> args;args.reserve(arguments.size());for(const auto& item:arguments)args.push_back(item.c_str());
        if(!sh_diag_report_message(context_,code.c_str(),args.data(),args.size(),span.has_value(),span?span->first:0,span?span->second:0,
                                   logical_file.empty()?nullptr:logical_file.c_str(),logical_line))throw error("diagnostic message report failed");
    }
    // The detail arrays are borrowed only during this call. LibDiag binds
    // their concrete replacement bytes to the immutable original snapshot.
    void report_details(const string& code,const string& message,const sh_diag_details& details,
                   std::optional<std::pair<size_t,size_t>> span={},const string& logical_file={},size_t logical_line=0) {
        if(!sh_diag_report_details(context_,code.c_str(),message.c_str(),span.has_value(),span?span->first:0,span?span->second:0,
               logical_file.empty()?nullptr:logical_file.c_str(),logical_line,&details))throw error("structured diagnostic report failed");
    }
    void report(const string& code,const string& message={},std::optional<std::pair<size_t,size_t>> span={},
                const string& logical_file={},size_t logical_line=0) {
        if(!sh_diag_report(context_,code.c_str(),message.c_str(),span.has_value(),span?span->first:0,span?span->second:0,
                           logical_file.empty()?nullptr:logical_file.c_str(),logical_line))throw error("diagnostic report failed");
    }
};
}
