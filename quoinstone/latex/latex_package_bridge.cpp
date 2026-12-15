#include "latex_runtime.h"

#include "../domscript/domscript_bindings.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace domtex {

namespace fs = std::filesystem;

namespace {

struct PackageCommand {
    std::string name;
    std::string function;
    bool optional_arguments = true;
    bool required_body = false;
};

struct PackageDescriptor {
    std::string name;
    fs::path root;
    fs::path style_path;
    fs::path domscript_path;
    std::vector<PackageCommand> commands;
};

static std::map<std::string, PackageDescriptor> g_loaded_packages;
static std::set<std::string> g_failed_packages;
static std::map<std::string, PackageCommand> g_commands;

std::string trim(std::string value) {
    auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char ch) {
        return std::isspace(ch) != 0;
    });
    auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char ch) {
        return std::isspace(ch) != 0;
    }).base();
    if (first >= last) {
        return "";
    }
    return std::string(first, last);
}

bool starts_with(const std::string& text, size_t pos, const std::string& needle) {
    return text.compare(pos, needle.size(), needle) == 0;
}

bool is_ident(char ch) {
    return std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_' || ch == '-' || ch == '.';
}

std::vector<std::string> split_top_level(const std::string& text, char separator) {
    std::vector<std::string> out;
    std::string current;
    int braces = 0;
    int brackets = 0;
    bool quoted = false;
    for (size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (ch == '"' && (i == 0 || text[i - 1] != '\\')) {
            quoted = !quoted;
        }
        if (!quoted) {
            if (ch == '{') {
                ++braces;
            } else if (ch == '}' && braces > 0) {
                --braces;
            } else if (ch == '[') {
                ++brackets;
            } else if (ch == ']' && brackets > 0) {
                --brackets;
            } else if (ch == separator && braces == 0 && brackets == 0) {
                out.push_back(trim(current));
                current.clear();
                continue;
            }
        }
        current.push_back(ch);
    }
    if (!current.empty() || !out.empty()) {
        out.push_back(trim(current));
    }
    return out;
}

std::string strip_group(std::string value) {
    value = trim(value);
    if (value.size() >= 2 && value.front() == '{' && value.back() == '}') {
        return value.substr(1, value.size() - 2);
    }
    return value;
}

std::string doml_escape(const std::string& value) {
    std::string out = "\"";
    for (char ch : value) {
        switch (ch) {
        case '\\': out += "\\\\"; break;
        case '"': out += "\\\""; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out.push_back(ch); break;
        }
    }
    out += "\"";
    return out;
}

std::map<std::string, std::string> parse_named_args(const std::string& text) {
    std::map<std::string, std::string> values;
    for (const auto& item : split_top_level(text, ',')) {
        if (item.empty()) {
            continue;
        }
        const auto eq = item.find('=');
        if (eq == std::string::npos) {
            values[trim(item)] = "true";
        } else {
            values[trim(item.substr(0, eq))] = strip_group(item.substr(eq + 1));
        }
    }
    return values;
}

std::string table_source(const std::map<std::string, std::string>& values) {
    std::string out = "%{\n";
    for (const auto& [key, value] : values) {
        out += "  " + doml_escape(key) + " => " + doml_escape(value) + ",\n";
    }
    out += "}";
    return out;
}

bool read_file(const fs::path& path, std::string& out) {
    std::ifstream in(path);
    if (!in) {
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    out = buffer.str();
    return true;
}

std::string find_value_line(const std::string& text, const std::string& key) {
    std::istringstream in(text);
    std::string line;
    const std::string prefix = key + ":";
    while (std::getline(in, line)) {
        line = trim(line);
        if (starts_with(line, 0, prefix)) {
            return trim(line.substr(prefix.size()));
        }
    }
    return "";
}

std::vector<PackageCommand> parse_commands(const std::string& text) {
    std::vector<PackageCommand> commands;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (!starts_with(line, 0, "% domlatex-command:")) {
            continue;
        }
        line = trim(line.substr(std::string("% domlatex-command:").size()));
        std::map<std::string, std::string> fields = parse_named_args(line);
        PackageCommand command;
        command.name = fields["name"];
        command.function = fields["function"];
        const auto optional_it = fields.find("optional_arguments");
        if (optional_it != fields.end()) {
            command.optional_arguments = optional_it->second != "false";
        }
        const auto body_it = fields.find("required_body");
        if (body_it != fields.end()) {
            command.required_body = body_it->second == "true";
        }
        if (!command.name.empty() && !command.function.empty()) {
            commands.push_back(command);
        }
    }
    return commands;
}

std::vector<fs::path> package_roots() {
    std::vector<fs::path> roots;
#ifdef DOMWEAVE_SOURCE_DIR
    roots.emplace_back(fs::path(DOMWEAVE_SOURCE_DIR) / "domimpl/domtex/domlatex/stdlib");
#endif
#ifdef DOMLATEX_STDLIB_DIR
    roots.emplace_back(DOMLATEX_STDLIB_DIR);
#endif
    if (const char* env = std::getenv("DOMLATEX_PACKAGE_PATH")) {
        for (const auto& item : split_top_level(env, ':')) {
            if (!item.empty()) {
                roots.emplace_back(item);
            }
        }
    }
    roots.emplace_back(fs::current_path());
    return roots;
}

bool resolve_package(const std::string& package_name, PackageDescriptor& desc) {
    for (const auto& root : package_roots()) {
        const fs::path direct = root / package_name / (package_name + ".sty");
        const fs::path nested = root / "packages" / package_name / (package_name + ".sty");
        for (const auto& sty : {direct, nested}) {
            if (fs::is_regular_file(sty)) {
                desc.name = package_name;
                desc.root = sty.parent_path();
                desc.style_path = sty;
                return true;
            }
        }
    }
    return false;
}

bool find_balanced(const std::string& source, size_t open_pos, char open_ch, char close_ch,
                   size_t& close_pos, std::string& body) {
    if (open_pos >= source.size() || source[open_pos] != open_ch) {
        return false;
    }
    int depth = 0;
    for (size_t i = open_pos; i < source.size(); ++i) {
        const char ch = source[i];
        if (ch == open_ch) {
            ++depth;
        } else if (ch == close_ch) {
            --depth;
            if (depth == 0) {
                close_pos = i;
                body = source.substr(open_pos + 1, i - open_pos - 1);
                return true;
            }
        }
    }
    return false;
}

bool parse_command_call(const std::string& source, size_t command_pos,
                        const PackageCommand& command,
                        size_t& end_pos,
                        std::map<std::string, std::string>& args) {
    size_t pos = command_pos + 1 + command.name.size();
    if (pos < source.size() && (std::isalpha(static_cast<unsigned char>(source[pos])) != 0 || source[pos] == '@')) {
        return false;
    }
    while (pos < source.size() && std::isspace(static_cast<unsigned char>(source[pos])) != 0) {
        ++pos;
    }
    if (command.optional_arguments && pos < source.size() && source[pos] == '[') {
        size_t close = 0;
        std::string body;
        if (!find_balanced(source, pos, '[', ']', close, body)) {
            return false;
        }
        args = parse_named_args(body);
        pos = close + 1;
        while (pos < source.size() && std::isspace(static_cast<unsigned char>(source[pos])) != 0) {
            ++pos;
        }
    }
    if (command.required_body) {
        if (pos >= source.size() || source[pos] != '{') {
            return false;
        }
        size_t close = 0;
        std::string body;
        if (!find_balanced(source, pos, '{', '}', close, body)) {
            return false;
        }
        args["body"] = body;
        pos = close + 1;
    }
    end_pos = pos;
    return true;
}

std::string preprocess_usepackages(LatexRuntime& runtime, const std::string& source) {
    std::string out;
    size_t pos = 0;
    while (pos < source.size()) {
        const size_t use = source.find("\\usepackage", pos);
        if (use == std::string::npos) {
            out.append(source.substr(pos));
            break;
        }
        out.append(source.substr(pos, use - pos));
        size_t scan = use + std::string("\\usepackage").size();
        while (scan < source.size() && std::isspace(static_cast<unsigned char>(source[scan])) != 0) {
            ++scan;
        }
        std::string options;
        if (scan < source.size() && source[scan] == '[') {
            size_t close = 0;
            if (!find_balanced(source, scan, '[', ']', close, options)) {
                out.append(source.substr(use, scan - use));
                pos = scan;
                continue;
            }
            scan = close + 1;
            while (scan < source.size() && std::isspace(static_cast<unsigned char>(source[scan])) != 0) {
                ++scan;
            }
        }
        if (scan >= source.size() || source[scan] != '{') {
            out.append("\\usepackage");
            pos = use + std::string("\\usepackage").size();
            continue;
        }
        size_t close = 0;
        std::string packages;
        if (!find_balanced(source, scan, '{', '}', close, packages)) {
            out.append(source.substr(use, scan - use));
            pos = scan;
            continue;
        }
        for (const auto& pkg : split_top_level(packages, ',')) {
            if (!pkg.empty() && !runtime.load_package(pkg, options)) {
                out += "\\PackageError{domlatex}{" + pkg + "}{Package load failed}";
            }
        }
        pos = close + 1;
    }
    return out;
}

} // namespace

bool LatexRuntime::load_package(const std::string& package_name,
                                const std::string& options) {
    install();
    const std::string name = trim(package_name);
    if (name.empty()) {
        return false;
    }
    if (g_loaded_packages.count(name) != 0) {
        return true;
    }
    if (g_failed_packages.count(name) != 0) {
        return false;
    }

    PackageDescriptor desc;
    if (!resolve_package(name, desc)) {
        g_failed_packages.insert(name);
        std::cerr << "domlatex: package '" << name << "' not found\n";
        return false;
    }

    std::string style;
    if (!read_file(desc.style_path, style)) {
        g_failed_packages.insert(name);
        return false;
    }
    std::string domscript_file = find_value_line(style, "% domlatex-domscript");
    if (!domscript_file.empty()) {
        desc.domscript_path = desc.root / domscript_file;
        std::string init_script;
        if (!read_file(desc.domscript_path, init_script)) {
            g_failed_packages.insert(name);
            std::cerr << "domlatex: package '" << name << "' missing Domscript file "
                      << desc.domscript_path << "\n";
            return false;
        }
        auto& bindings = domscript();
        if (!bindings.execute_script(init_script, desc.domscript_path.string())) {
            g_failed_packages.insert(name);
            return false;
        }
    }

    desc.commands = parse_commands(style);
    if (desc.commands.empty()) {
        std::cerr << "domlatex: package '" << name << "' declares no bridge commands\n";
    }

    std::map<std::string, std::string> init_args = parse_named_args(options);
    if (!init_args.empty()) {
        std::string ignored;
        domscript().call_function(name + "_init", table_source(init_args), ignored,
                                  "<domlatex-package-init:" + name + ">");
    }

    for (const auto& command : desc.commands) {
        g_commands[command.name] = command;
    }
    g_loaded_packages[name] = desc;
    return true;
}

std::string LatexRuntime::preprocess_packages(const std::string& source,
                                              const std::string&) {
    std::string current = preprocess_usepackages(*this, source);
    std::string out;
    size_t pos = 0;
    while (pos < current.size()) {
        const size_t slash = current.find('\\', pos);
        if (slash == std::string::npos) {
            out.append(current.substr(pos));
            break;
        }
        out.append(current.substr(pos, slash - pos));
        size_t name_end = slash + 1;
        while (name_end < current.size() && is_ident(current[name_end])) {
            ++name_end;
        }
        const std::string command_name = current.substr(slash + 1, name_end - slash - 1);
        auto it = g_commands.find(command_name);
        if (it == g_commands.end()) {
            out.push_back('\\');
            pos = slash + 1;
            continue;
        }

        size_t end_pos = 0;
        std::map<std::string, std::string> args;
        if (!parse_command_call(current, slash, it->second, end_pos, args)) {
            out.append(current.substr(slash, name_end - slash));
            pos = name_end;
            continue;
        }
        std::string generated;
        if (!domscript().call_function(it->second.function, table_source(args), generated,
                                       "<domlatex-command:" + command_name + ">")) {
            out += "\\PackageError{domlatex}{" + command_name + "}{Domscript command failed}";
        } else {
            out += generated;
        }
        pos = end_pos;
    }
    return out;
}

} // namespace domtex
