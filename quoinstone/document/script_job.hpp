#pragma once

#include <quoinstone/document.hpp>
#include "functions.hpp"
#include "token_machine.hpp"
#include <filesystem>
#include <map>

namespace quoinstone::document {

struct ScriptBindings {
    std::function<std::string(unsigned)> get_count;
    std::function<void(unsigned, int)> set_count;
    std::function<std::string(std::string_view)> expand;
    std::function<void(const std::string&, unsigned, std::string_view)> define_macro;
    std::function<void(std::string_view, std::string_view)> set_typography;
    std::function<void(const std::string&)> register_package;
    std::function<void(const std::string&, const std::string&, const std::string&)> register_class;
};

class ScriptJob {
public:
    using Evaluators = std::map<std::string, DocumentScript>;
    ScriptJob(const Evaluators&, const std::string& file, bool latex, const std::string& texlib = {}, ResourcePolicy policy = {}, Result* tracking = nullptr);
    std::string prepare(std::string_view source, const std::string& format_script);
    TokenMachine::ScriptOutput execute(std::size_t id, const ScriptBindings&);
    std::pair<std::string, std::string> input(std::string_view name, std::string_view parent);
    std::string read_svg(std::string_view name, std::string_view parent);
    std::string read_format(const std::filesystem::path& path) { return read_resource(path,{},true,true); }
    void dump(format_io::Writer&) const;
    void load(format_io::Reader&);
    const std::string& font_size() const noexcept { return font_size_; }
    const std::string& paper_size() const noexcept { return paper_size_; }

private:
    enum class Kind { inline_code, package, document_class, function_definition, function_expression, function_statement };
    struct Action {
        Kind kind;
        std::string language, code, name;
        std::filesystem::path file;
    };

    std::string queue(Action);
    std::filesystem::path find_file(std::string_view name, bool script_only) const;
    std::filesystem::path approved(const std::filesystem::path&, bool host_selected=false) const;
    std::string read_resource(const std::filesystem::path&, std::string_view parent = {}, bool binary = false, bool host_selected = false);
    std::string activate(std::string_view name, Kind, const ScriptBindings&);

    const Evaluators& evaluators_;
    std::filesystem::path root_, active_dir_, texlib_;
    bool latex_;
    ResourcePolicy policy_;
    Result* tracking_;
    std::size_t resource_bytes_ = 0;
    std::vector<std::filesystem::path> allowed_;
    std::string root_id_;

    std::vector<Action> actions_;
    std::map<std::string, std::string> packages_;
    std::map<std::string, bool> loaded_;
    std::string font_size_, paper_size_;
    std::size_t remaining_ = 10000, script_bytes_ = 0, depth_ = 0;
    Functions functions_;
};

}
