#include "expander.h"
#include <algorithm>
#include <cctype>

namespace quotex {

Expander::Expander() {}

void Expander::define(const std::string& name, const std::string& replacement,
                      const std::vector<std::string>& params) {
    macros_[name] = {replacement, params, false, false};
}

std::string Expander::expand(const std::string& input) {
    return expand_impl(input, nullptr);
}

std::string Expander::expand_with_sections(const std::string& input,
                                           std::vector<std::size_t>& section_offsets) {
    section_offsets.clear();
    return expand_impl(input, &section_offsets);
}

std::string Expander::expand_impl(const std::string& input,
                                  std::vector<std::size_t>* section_offsets) {
    auto expand_impl = [&](auto&& self, const std::string& text, int depth, bool respect_protected) -> std::string {
        if (depth > 100) return text;
        std::string out;
        for (size_t i = 0; i < text.size();) {
            if (text[i] != '\\') {
                out.push_back(text[i++]);
                continue;
            }
            size_t j = i + 1;
            while (j < text.size() && std::isalpha(static_cast<unsigned char>(text[j]))) ++j;
            if (j == i + 1 && j < text.size()) ++j;
            std::string name = text.substr(i + 1, j - i - 1);
            if (section_offsets && depth == 0 &&
                (name == "section" || name == "subsection")) {
                section_offsets->push_back(out.size());
            }
            auto it = macros_.find(name);
            if (it == macros_.end()) {
                out.append(text, i, j - i);
                i = j;
                continue;
            }
            const auto& macro = it->second;
            if (respect_protected && macro.is_protected) {
                out.append(text, i, j - i);
                i = j;
                continue;
            }
            std::vector<std::string> args;
            size_t k = j;
            auto skip_ws = [&]() {
                while (k < text.size() && std::isspace(static_cast<unsigned char>(text[k]))) ++k;
            };
            for (size_t p = 0; p < macro.params.size(); ++p) {
                skip_ws();
                // LaTeX-style optional arguments are conventionally named
                // "options" (or "opt").  They are enclosed in square
                // brackets and may be omitted without consuming the next
                // mandatory argument.
                const bool optional = macro.params[p] == "options" ||
                                      macro.params[p] == "opt" ||
                                      macro.params[p] == "optional";
                if (optional && (k >= text.size() || text[k] != '[')) {
                    args.emplace_back();
                    continue;
                }
                if (k >= text.size()) {
                    args.emplace_back();
                    continue;
                }
                if (optional && text[k] == '[') {
                    size_t start = ++k;
                    int bracket_depth = 1;
                    while (k < text.size() && bracket_depth > 0) {
                        if (text[k] == '[') ++bracket_depth;
                        else if (text[k] == ']') --bracket_depth;
                        ++k;
                    }
                    if (bracket_depth == 0) {
                        args.push_back(text.substr(start, k - start - 1));
                    } else {
                        args.push_back(text.substr(start));
                    }
                    continue;
                }
                if (text[k] == '{') {
                    int depth_brace = 0;
                    size_t start = ++k;
                    while (k < text.size()) {
                        if (text[k] == '{') ++depth_brace;
                        else if (text[k] == '}') {
                            if (depth_brace == 0) break;
                            --depth_brace;
                        }
                        ++k;
                    }
                    args.push_back(text.substr(start, k - start));
                    if (k < text.size() && text[k] == '}') ++k;
                } else {
                    size_t start = k;
                    while (k < text.size() && !std::isspace(static_cast<unsigned char>(text[k])) &&
                           text[k] != '{' && text[k] != '}') {
                        ++k;
                    }
                    args.push_back(text.substr(start, k - start));
                }
            }
            std::string replacement = macro.replacement;
            for (size_t idx = 0; idx < macro.params.size(); ++idx) {
                std::string needle = "#" + std::to_string(idx + 1);
                const std::string arg = idx < args.size() ? args[idx] : std::string{};
                size_t pos = 0;
                while ((pos = replacement.find(needle, pos)) != std::string::npos) {
                    replacement.replace(pos, needle.size(), arg);
                    pos += arg.size();
                }
            }
            out.append(self(self, replacement, depth + 1, respect_protected));
            i = k;
        }
        return out;
    };
    return expand_impl(expand_impl, input, 0, false);
}

bool Expander::is_defined(const std::string& name) const {
    return macros_.find(name) != macros_.end();
}

std::string Expander::expand_cs(const std::string& name) {
    auto it = macros_.find(name);
    if (it == macros_.end()) return "\\" + name;
    return it->second.replacement;
}

void Expander::define_protected(const std::string& name, const std::string& replacement) {
    auto& m = macros_[name];
    m.replacement = replacement;
    m.is_protected = true;
}

std::string Expander::expanded(const std::string& input) {
    auto result = expand(input);
    return result;
}

} // namespace quotex
