#pragma once

#include <lazuli/cli.hpp>
#include <lazuli/repl.hpp>

namespace lazuli {
namespace interactive_detail {
inline std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == text.npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

inline std::string list(const std::vector<std::string>& names, std::string_view prefix = {}) {
    std::string result;
    for (const auto& name : names) {
        if (!name.starts_with(prefix)) continue;
        if (!result.empty()) result += '\n';
        result += name;
    }
    return result.empty() ? "No matches" : result;
}

inline const std::vector<std::string>& features() {
    static const auto names = make_registry().feature_names();
    return names;
}

inline std::vector<replgen::Candidate> require_completion(std::string_view source, std::size_t caret) {
    auto feature_byte = [](char c) {
        return c == '/' || c == '-' || c == '_' || c == '.' ||
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    };
    auto begin = caret;
    while (begin && feature_byte(source[begin - 1])) --begin;
    if (!begin || (source[begin - 1] != '\'' && source[begin - 1] != '"')) return {};
    auto lead = trim(source.substr(0, begin - 1));
    if (lead.ends_with('(')) {
        lead.remove_suffix(1);
        lead = trim(lead);
    }
    if (lead != "require") return {};
    auto end = caret;
    while (end < source.size() && feature_byte(source[end])) ++end;
    const auto prefix = source.substr(begin, caret - begin);
    std::vector<replgen::Candidate> out;
    for (const auto& name : features()) {
        if (name.starts_with(prefix)) out.push_back({{begin,end}, name, name, 80});
    }
    return out;
}

inline std::string preview(std::string text) {
    // Leave room for the truncation notice and for preceding pane output.
    constexpr auto marker = "\n[directive output truncated]";
    auto end = std::min(text.size(), replgen::max_output - 128);
    auto newline = text.find('\n');
    for (unsigned line = 1; line < 1800 && newline < end; ++line)
        newline = text.find('\n', newline + 1);
    end = std::min(end, newline);
    if (end == text.size() || (end == text.size() - 1 && text.back() == '\n')) {
        if (text.ends_with('\n')) text.pop_back();
        return text;
    }
    while (!replgen::boundary(text, end)) --end;
    text.resize(end);
    text += marker;
    return text;
}
}

class InteractiveLanguage final : public ReplLanguage {
public:
    enum class SourceView { Check, Ast, Bytecode, Directives };

    replgen::Analysis analyze(std::string_view source) override {
        return repl_detail::analyze(source, interpreter().local_names());
    }

    std::vector<replgen::Candidate> complete(std::string_view source, std::size_t caret) override {
        if (!replgen::boundary(source, caret)) return {};
        auto features = interactive_detail::require_completion(source, caret);
        if (!features.empty()) return replgen::rank(source, std::move(features));
        return ReplLanguage::complete(source, caret);
    }

    replgen::Result source_view(SourceView view, std::string_view source) {
        if (interactive_detail::trim(source).empty()) return {false, "Expected Ruby source"};
        try {
            std::vector<Directive> directives;
            auto node = parse(source, "(eval)", interpreter().local_names(), &directives);
            if (view == SourceView::Ast) {
                std::ostringstream out;
                cli_detail::ast(out, node);
                return {true, interactive_detail::preview(out.str())};
            }
            if (view == SourceView::Directives) {
                std::string out;
                for (const auto& directive : directives) {
                    if (!out.empty()) out += '\n';
                    out += source.substr(directive.span.begin, directive.span.end - directive.span.begin);
                }
                return {true, out.empty() ? "No source directives" : interactive_detail::preview(std::move(out))};
            }
            auto program = compile(node);
            verify(program);
            if (view == SourceView::Bytecode) return {true, interactive_detail::preview(disassemble(program))};
            return {true, "Syntax OK"};
        } catch (const ParseError& e) {
            return {false, repl_detail::diagnostic(source, e)};
        } catch (const BytecodeError& e) {
            return {false, repl_detail::diagnostic(source, e.span, "CompileError", e.what())};
        }
    }

    replgen::Result locals(std::string_view prefix) {
        std::string out;
        for (const auto& name : interpreter().local_names()) {
            if (!name.starts_with(prefix)) continue;
            if (!out.empty()) out += '\n';
            out += name + " = " + interpreter().get_local(name).inspect();
            if (out.size() > replgen::max_output) break;
        }
        return {true, out.empty() ? "No matching local variables" : interactive_detail::preview(std::move(out))};
    }

    replgen::Result symbols(std::string_view prefix) {
        return {true, interactive_detail::preview(interactive_detail::list(interpreter().method_names(), prefix))};
    }

    replgen::Result require_feature(std::string_view name) {
        const auto& features = interactive_detail::features();
        if (name.empty()) return {false, "Usage: @:require FEATURE"};
        if (std::find(features.begin(), features.end(), name) == features.end())
            return {false, "Unknown built-in feature: " + std::string(name) + " (see @:features)"};
        return {true, interpreter().require(name) ? "Loaded " + std::string(name) : "Already loaded: " + std::string(name)};
    }

    replgen::Result loaded() {
        return {true, interactive_detail::preview(interpreter().get_global("$LOADED_FEATURES").inspect())};
    }

    replgen::Result reset() {
        reset_interpreter();
        return {true, "Interpreter reset"};
    }

    replgen::Result debug(std::string_view command) override {
        const auto split = command.find_first_of(" \t");
        if (command.substr(0, split) == "locals")
            return locals(split == command.npos ? std::string_view{} : interactive_detail::trim(command.substr(split)));
        if (command == "loaded") return loaded();
        return {false, "Lazuli debug commands: locals [PREFIX], loaded"};
    }
};

inline std::unique_ptr<replgen::Language> make_interactive_language() {
    return std::make_unique<InteractiveLanguage>();
}

inline void configure_interactive(replgen::Registry& registry) {
    configure_repl(registry);
    using Context = replgen::DirectiveContext;
    using Result = replgen::Result;
    using View = InteractiveLanguage::SourceView;
    for (auto [name, view] : {std::pair{"check", View::Check}, {"ast", View::Ast},
                              {"bytecode", View::Bytecode}, {"source-directives", View::Directives}}) {
        registry.directive(name, [view](Context& ctx, std::string_view source) {
            return dynamic_cast<InteractiveLanguage&>(ctx.language).source_view(view, source);
        });
    }
    registry.directive("features", [](Context&, std::string_view args) {
        return Result{true, interactive_detail::list(interactive_detail::features(), interactive_detail::trim(args))};
    });
    registry.directive("require", [](Context& ctx, std::string_view args) {
        return dynamic_cast<InteractiveLanguage&>(ctx.language).require_feature(interactive_detail::trim(args));
    });
    registry.directive("locals", [](Context& ctx, std::string_view args) {
        return dynamic_cast<InteractiveLanguage&>(ctx.language).locals(interactive_detail::trim(args));
    });
    registry.directive("symbols", [](Context& ctx, std::string_view args) {
        return dynamic_cast<InteractiveLanguage&>(ctx.language).symbols(interactive_detail::trim(args));
    });
    registry.directive("loaded", [](Context& ctx, std::string_view args) {
        if (!interactive_detail::trim(args).empty()) return Result{false, "Usage: @:loaded"};
        return dynamic_cast<InteractiveLanguage&>(ctx.language).loaded();
    });
    registry.directive("reset", [](Context& ctx, std::string_view args) {
        if (!interactive_detail::trim(args).empty()) return Result{false, "Usage: @:reset"};
        return dynamic_cast<InteractiveLanguage&>(ctx.language).reset();
    });
    registry.directive("ruby-help", [](Context& ctx, std::string_view) {
        const auto& p = ctx.settings.directive_prefix;
        return Result{true,
            p + "check SOURCE: parse and verify without execution\n" +
            p + "ast SOURCE: display the parsed AST\n" +
            p + "bytecode SOURCE: disassemble verified VM bytecode\n" +
            p + "source-directives SOURCE: list Ruby source comment directives\n" +
            p + "features [PREFIX]: list built-in requireable features\n" +
            p + "require FEATURE: load a built-in feature into this pane\n" +
            p + "loaded: show this pane's loaded features\n" +
            p + "locals [PREFIX]: inspect this pane's locals\n" +
            p + "symbols [PREFIX]: list top-level method and constant names\n" +
            p + "reset: replace this pane's VM with a fresh one\n" +
            p + "ruby-version: display the Lazuli version and compatibility target"};
    });
}
}
