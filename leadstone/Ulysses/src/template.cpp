// template.cpp — Jinja-compatible subset with safe includes and inheritance.
#include "domhttp/template.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <spdlog/spdlog.h>

namespace domhttp {

namespace {

std::string trim(std::string_view value) {
    size_t first = 0;
    while (first < value.size() &&
           std::isspace(static_cast<unsigned char>(value[first]))) {
        ++first;
    }
    size_t last = value.size();
    while (last > first &&
           std::isspace(static_cast<unsigned char>(value[last - 1]))) {
        --last;
    }
    return std::string(value.substr(first, last - first));
}

std::string quoted_argument(std::string_view statement) {
    const auto first = statement.find('"');
    if (first != std::string_view::npos) {
        const auto last = statement.find('"', first + 1);
        if (last != std::string_view::npos) {
            return std::string(statement.substr(first + 1, last - first - 1));
        }
    }
    const auto first_single = statement.find('\'');
    if (first_single != std::string_view::npos) {
        const auto last = statement.find('\'', first_single + 1);
        if (last != std::string_view::npos) {
            return std::string(statement.substr(first_single + 1, last - first_single - 1));
        }
    }
    return trim(statement);
}

std::string lookup_variable(
    std::string_view expression,
    const std::unordered_map<std::string, std::string>& vars) {
    const std::string key = trim(expression);
    const auto direct = vars.find(key);
    if (direct != vars.end()) return direct->second;
    return {};
}

std::string replace_block(std::string source,
                          std::string_view name,
                          std::string_view replacement) {
    const std::string open = "{% block " + std::string(name) + " %}";
    const std::string close = "{% endblock %}";
    const auto begin = source.find(open);
    if (begin == std::string::npos) return source;
    const auto content_begin = begin + open.size();
    const auto end = source.find(close, content_begin);
    if (end == std::string::npos) return source;
    source.replace(begin, end + close.size() - begin, replacement);
    return source;
}

std::string apply_child_blocks(std::string parent, std::string_view child) {
    size_t cursor = 0;
    while ((cursor = child.find("{% block ", cursor)) != std::string_view::npos) {
        const auto name_begin = cursor + 9;
        const auto name_end = child.find(" %}", name_begin);
        if (name_end == std::string_view::npos) break;
        const auto body_begin = name_end + 3;
        const auto body_end = child.find("{% endblock %}", body_begin);
        if (body_end == std::string_view::npos) break;
        parent = replace_block(parent, trim(child.substr(name_begin, name_end - name_begin)),
                                child.substr(body_begin, body_end - body_begin));
        cursor = body_end + 14;
    }
    return parent;
}

} // namespace

TemplateEngine::TemplateEngine(std::string template_dir)
    : template_dir_(std::move(template_dir)) {}

std::string TemplateEngine::render(std::string_view name,
                                   const std::unordered_map<std::string, std::string>& vars) {
    std::vector<std::string> stack;
    return render_template(name, vars, stack);
}

std::string TemplateEngine::render_string(
    std::string_view source,
    const std::unordered_map<std::string, std::string>& vars) {
    std::vector<std::string> stack;
    return render_source(source, vars, stack);
}

void TemplateEngine::set_template_dir(std::string dir) {
    template_dir_ = std::move(dir);
}

std::string TemplateEngine::render_template(
    std::string_view name,
    const std::unordered_map<std::string, std::string>& vars,
    std::vector<std::string>& include_stack) {
    const std::string template_name(name);
    if (template_name.empty() || include_stack.size() >= 32 ||
        std::find(include_stack.begin(), include_stack.end(), template_name) !=
            include_stack.end()) {
        spdlog::error("Template include/inheritance cycle or depth limit at '{}'", template_name);
        return {};
    }

    const std::string source = load_file(template_name);
    if (source.empty()) return {};
    include_stack.push_back(template_name);

    std::string resolved = source;
    const auto extends_begin = resolved.find("{% extends ");
    if (extends_begin != std::string::npos) {
        const auto tag_end = resolved.find("%}", extends_begin);
        if (tag_end != std::string::npos) {
            const auto parent_name = quoted_argument(
                std::string_view(resolved).substr(extends_begin + 11,
                                                   tag_end - extends_begin - 11));
            std::string parent = load_file(parent_name);
            if (!parent.empty()) {
                parent = apply_child_blocks(std::move(parent), resolved);
                resolved = std::move(parent);
            }
        }
    }

    auto output = render_source(resolved, vars, include_stack);
    include_stack.pop_back();
    return output;
}

std::string TemplateEngine::render_source(
    std::string_view source,
    const std::unordered_map<std::string, std::string>& vars,
    std::vector<std::string>& include_stack) {
    std::string result;
    result.reserve(source.size());
    size_t cursor = 0;

    while (cursor < source.size()) {
        const auto variable = source.find("{{", cursor);
        const auto tag = source.find("{%", cursor);
        const size_t next = std::min(
            variable == std::string_view::npos ? source.size() : variable,
            tag == std::string_view::npos ? source.size() : tag);
        result.append(source.substr(cursor, next - cursor));
        if (next == source.size()) break;

        if (next == variable) {
            const auto end = source.find("}}", next + 2);
            if (end == std::string_view::npos) {
                result.append(source.substr(next));
                break;
            }
            result += lookup_variable(source.substr(next + 2, end - next - 2), vars);
            cursor = end + 2;
            continue;
        }

        const auto end = source.find("%}", next + 2);
        if (end == std::string_view::npos) {
            result.append(source.substr(next));
            break;
        }
        const auto statement = trim(source.substr(next + 2, end - next - 2));
        if (statement.rfind("include ", 0) == 0) {
            result += render_template(quoted_argument(statement.substr(8)), vars, include_stack);
        }
        // Block, extends, comments, and unsupported control tags are omitted
        // after inheritance is resolved. No template code is ever executed.
        cursor = end + 2;
    }
    return result;
}

std::string TemplateEngine::load_file(std::string_view name) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(fs::path(template_dir_), ec);
    if (ec) {
        spdlog::warn("Invalid template directory '{}'", template_dir_);
        return {};
    }

    const fs::path requested(name);
    if (requested.empty() || requested.is_absolute()) {
        spdlog::warn("Rejected unsafe template path '{}'", name);
        return {};
    }
    const fs::path full = fs::weakly_canonical(root / requested, ec);
    if (ec) {
        spdlog::warn("Template not found: {}", name);
        return {};
    }

    const auto relative = fs::relative(full, root, ec);
    if (ec || relative.empty() || relative == ".." ||
        relative.string().rfind("../", 0) == 0) {
        spdlog::warn("Rejected template traversal '{}'", name);
        return {};
    }

    std::ifstream file(full, std::ios::binary);
    if (!file.is_open()) {
        spdlog::warn("Template not found: {}", full.string());
        return {};
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    return ss.str();
}

} // namespace domhttp
