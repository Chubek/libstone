#ifndef QUOINLATEX_XTL_SCRIPT_SOURCES_HPP
#define QUOINLATEX_XTL_SCRIPT_SOURCES_HPP

#include "../../integrations/xtl.hpp"

#include <cctype>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace quoinlatex {

// Opt-in source transform for trusted scripts. Generated text is not rescanned.
class XtlScriptSources {
public:
    void add_class(std::string name, std::string source) {
        add(classes_, std::move(name), std::move(source));
    }
    void add_package(std::string name, std::string source) {
        add(packages_, std::move(name), std::move(source));
    }
    domtex::integrations::Xtl& engine() noexcept { return engine_; }

    std::string transform(const std::string& input) {
        std::string out;
        for (std::size_t i = 0; i < input.size();) {
            if (input[i] == '%') {
                auto end = input.find('\n', i);
                if (end == std::string::npos) { out.append(input, i); break; }
                out.append(input, i, end - i + 1);
                i = end + 1;
                continue;
            }
            if (input[i] != '\\') { out.push_back(input[i++]); continue; }
            const auto start = i++;
            if (i < input.size() && alpha(input[i])) {
                while (i < input.size() && alpha(input[i])) ++i;
            } else if (i < input.size()) {
                ++i;
            }
            const auto name = input.substr(start + 1, i - start - 1);
            if (name != "quoinxtl" && name != "quoinxtlclass" &&
                name != "quoinxtlpackage") {
                out.append(input, start, i - start);
                continue;
            }
            while (i < input.size() && std::isspace(static_cast<unsigned char>(input[i]))) ++i;
            if (i == input.size() || input[i] != '{')
                throw std::runtime_error("\\" + name + " requires a braced argument");
            const auto begin = ++i;
            std::size_t depth = 1;
            while (i < input.size() && depth) {
                if (input[i] == '{') ++depth;
                else if (input[i] == '}') --depth;
                if (depth) ++i;
            }
            if (depth) throw std::runtime_error("unclosed argument to \\" + name);
            const auto argument = input.substr(begin, i - begin);
            ++i;
            std::string source = argument;
            if (name != "quoinxtl") {
                const auto& entries = name == "quoinxtlclass" ? classes_ : packages_;
                auto found = entries.find(argument);
                if (found == entries.end())
                    throw std::runtime_error("unknown " + name + ": " + argument);
                source = found->second;
            }
            auto result = engine_.eval(source);
            if (result.status != XTL_OK)
                throw std::runtime_error(name + ": " + result.text);
            out += result.text;
        }
        return out;
    }

private:
    using Registry = std::unordered_map<std::string, std::string>;
    static bool alpha(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }
    static void add(Registry& registry, std::string name, std::string source) {
        if (name.empty()) throw std::invalid_argument("empty script source name");
        if (!registry.emplace(std::move(name), std::move(source)).second)
            throw std::invalid_argument("duplicate script source name");
    }
    domtex::integrations::Xtl engine_;
    Registry classes_;
    Registry packages_;
};

} // namespace quoinlatex
#endif
