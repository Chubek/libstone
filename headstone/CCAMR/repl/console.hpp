#pragma once

#include "../tools/tool_support.hpp"

#include <replgen/ccamr.hpp>

#include <filesystem>

namespace ccamr_console {

namespace rg = replgen;

inline constexpr std::string_view expression_prefix = "return ";

struct Input {
    rg::Analysis analysis;
    std::string chunk;
};

inline Input prepare(std::string_view source) {
    auto chunk = rg::lua_detail::analyze(source);
    if (chunk.state == rg::ParseState::complete)
        return {std::move(chunk), std::string(source)};

    std::string expression(expression_prefix);
    expression += source;
    auto wrapped = rg::lua_detail::analyze(expression);
    if (wrapped.state == rg::ParseState::complete) {
        // The extra "return " is an execution detail, not an editor range.
        const auto prefix = expression_prefix.size();
        for (auto& node : wrapped.nodes) {
            node.range.begin = std::max(node.range.begin, prefix) - prefix;
            node.range.end = std::max(node.range.end, prefix) - prefix;
        }
        chunk.state = rg::ParseState::complete;
        chunk.diagnostic.clear();
        chunk.nodes = std::move(wrapped.nodes);
        return {std::move(chunk), std::move(expression)};
    }
    if (chunk.state == rg::ParseState::invalid && wrapped.state == rg::ParseState::incomplete) {
        chunk.state = wrapped.state;
        chunk.indent = wrapped.indent;
        chunk.diagnostic = std::move(wrapped.diagnostic);
    }
    return {std::move(chunk), {}};
}

inline std::string preview(std::string_view text, std::size_t limit) {
    if (text.size() <= limit) return std::string(text);
    while (limit > 0 && !rg::boundary(text, limit)) --limit;
    return std::string(text.substr(0, limit)) + " [truncated]";
}

inline std::string display(const ccamr::Value& value, std::size_t limit) {
    if (const auto* string = value.as_string()) return preview(*string, limit);
    std::string text;
    return ccamr::value_tostring(value, text) ? text : value.type();
}

inline std::string describe(const ccamr::Error& error) {
    std::string output = error.what();
    for (const auto& frame : error.trace()) {
        output += "\n  " + frame.label;
        if (!frame.source_id.empty()) output += " in " + frame.source_id;
        if (frame.where.begin.line != 0) output += ':' + std::to_string(frame.where.begin.line);
    }
    return preview(output, 8192);
}

inline bool identifier(std::string_view text) {
    if (text.empty() || !ccamr::lexer_detail::is_alpha(text.front())) return false;
    return std::all_of(text.begin() + 1, text.end(), ccamr::lexer_detail::is_alnum) &&
           ccamr::lexer_detail::keyword_kind(text) == ccamr::TokenKind::name;
}

class Console final : public rg::Language {
    struct Session {
        ccamr::Engine engine;
        ccamr::ExecResult run;
        ccamr::Value globals;
        bool have_result = false;
        std::string last_error;

        Session() {
            if (!engine.is_open() ||
                !engine.register_function(ccamr::stdlib::detail::kHostWrite, rg::lua_detail::write))
                throw std::runtime_error("cannot initialize CCAMR");
            // Capture standard functions before submissions can overwrite their globals.
            // A packed result preserves interior and trailing nils and distinguishes
            // a zero-result statement from an explicit `return nil`.
            run = ccamr::run_retained(*engine.state(), R"(
                local compile, raise, pack, globals = load, error, table.pack, _G
                return function(source, name)
                    if source == nil then return globals end
                    local chunk, err = compile(source, name, 't', globals)
                    if not chunk then raise(err, 0) end
                    return pack(chunk())
                end
            )");
            // The VM itself roots the globals table throughout the session.
            globals = run.call();
        }
    };

    std::unique_ptr<Session> session_ = std::make_unique<Session>();

    static std::string results(const ccamr::Value& packed, bool inspect) {
        const auto* object = ccamr::as_table_object(packed);
        if (!object) throw std::runtime_error("CCAMR did not return a result list");
        const auto count = object->table.raw_get(std::string_view("n"));
        const auto* size = count.as_integer();
        if (!size || *size < 0) throw std::runtime_error("Invalid CCAMR result count");
        if (*size == 0) return inspect ? "(no values returned)" : "";

        constexpr std::int64_t max_results = 32;
        std::string output;
        for (std::int64_t index = 1; index <= std::min(*size, max_results); ++index) {
            if (index != 1) output += inspect ? '\n' : '\t';
            const auto value = object->table.raw_get_int(index);
            if (inspect) output += '[' + std::to_string(index) + "] " + value.type() + ": ";
            output += display(value, 1024);
            if (inspect && index == 1) {
                if (const auto* table = ccamr::as_table_object(value)) {
                    ccamr::Value key, entry;
                    for (int i = 0; i < 8 && table->table.next(key, key, entry); ++i)
                        output += "\n  " + display(key, 80) + " = " + display(entry, 160);
                }
            }
        }
        if (*size > max_results) output += "\n[additional results omitted]";
        return output;
    }

    rg::Result execute(std::string_view chunk, std::string name, const rg::Execution& context) {
        if (context.cancelled) return {false, "Cancelled"};
        rg::lua_detail::Scope output(context);
        try {
            const ccamr::Value args[]{ccamr::Value(std::string(chunk)), ccamr::Value(std::move(name))};
            const auto packed = session_->run.call_fresh_budget(args, &context.cancelled);
            session_->have_result = true;
            return {true, results(packed, false)};
        } catch (const ccamr::Error& error) {
            session_->last_error = describe(error);
            return {false, session_->last_error};
        }
    }

public:
    bool background_safe() const noexcept override { return true; }
    rg::Analysis analyze(std::string_view source) override { return prepare(source).analysis; }

    rg::Result evaluate(std::string_view source, const rg::Execution& context) override {
        auto input = prepare(source);
        if (input.analysis.state != rg::ParseState::complete)
            return {false, std::move(input.analysis.diagnostic)};
        return execute(input.chunk, "=iccamr", context);
    }

    rg::Result inspect() override {
        if (!session_->have_result) return {true, "No successful evaluation yet"};
        return {true, results(session_->run.last_call_result(), true)};
    }

    rg::Result debug(std::string_view command) override {
        if (command.empty() || command == "help")
            return {true, "@debug last-error — show the most recent VM failure and any captured frames"};
        if (command != "last-error") return {false, "Unknown debug command; try @debug help"};
        return {true, session_->last_error.empty() ? "No VM failure recorded" : session_->last_error};
    }

    void reset() { session_ = std::make_unique<Session>(); }

    std::vector<rg::Candidate> complete(std::string_view source, std::size_t caret) override {
        using Kind = ccamr::TokenKind;
        if (!rg::boundary(source, caret)) return {};
        const auto word = rg::lua_detail::word(source, caret);
        const auto prefix = source.substr(word.begin, caret - word.begin);
        for (const auto& item : rg::lua_detail::analyze(source).highlights) {
            if (item.range.begin < caret && caret <= item.range.end &&
                (item.role == rg::Role::comment || item.role == rg::Role::literal)) return {};
        }

        auto value = session_->globals;
        const auto tokens = ccamr::lex(source.substr(0, word.begin));
        auto dot = tokens.size() - 1;  // Ignore EOF.
        const bool member = dot != 0 && tokens[dot - 1].kind == Kind::dot;
        if (member) {
            auto first = dot;
            while (first >= 2 && tokens[first - 1].kind == Kind::dot &&
                   tokens[first - 2].kind == Kind::name) first -= 2;
            if (first == dot || (first != 0 && tokens[first - 1].kind == Kind::dot)) return {};
            for (auto index = first; index < dot; index += 2) {
                const auto* table = ccamr::as_table_object(value);
                if (!table) return {};
                value = table->table.raw_get(std::string_view(tokens[index].text));
            }
        }

        std::vector<rg::Candidate> matches;
        if (const auto* table = ccamr::as_table_object(value)) {
            ccamr::Value key, entry;
            for (int i = 0; i < 512 && table->table.next(key, key, entry); ++i) {
                const auto* name = key.as_string();
                if (name && name->starts_with(prefix) && identifier(*name))
                    matches.push_back({word, *name, *name + " : " + entry.type(), 70});
            }
        }
        if (!member) {
            for (int i = static_cast<int>(Kind::kw_and); i <= static_cast<int>(Kind::kw_while); ++i) {
                const std::string_view keyword = ccamr::to_string(static_cast<Kind>(i));
                if (keyword.starts_with(prefix))
                    matches.push_back({word, std::string(keyword), std::string(keyword), 50});
            }
        }
        return matches;
    }

    rg::Result globals(std::string_view prefix) const {
        const auto* object = ccamr::as_table_object(session_->globals);
        ccamr::Value key, value;
        std::vector<std::string> lines;
        bool truncated = false;
        for (int i = 0; object->table.next(key, key, value); ++i) {
            if (i == 512 || lines.size() == 128) {
                truncated = true;
                break;
            }
            if (const auto* name = key.as_string(); name && name->starts_with(prefix))
                lines.push_back(preview(*name, 128) + " : " + value.type());
        }
        std::sort(lines.begin(), lines.end());
        std::string text;
        for (const auto& line : lines) text += line + '\n';
        if (truncated) text += "[global listing truncated]";
        if (text.empty()) text = "No matching globals";
        return {true, std::move(text)};
    }

    rg::Result load(std::string_view argument, const rg::Sink& write) {
        const std::string path(argument);
        if (path.empty()) return {false, "Usage: @load PATH"};
        if (path.find('\0') != path.npos || !std::filesystem::is_regular_file(path))
            return {false, "Expected a regular Lua source file"};
        ccamr::Limits limits;
        limits.source_bytes = rg::max_input;
        std::string source, error;
        if (!ccamr_tool::read_source_file(path, limits, source, error)) return {false, std::move(error)};

        // REPLGen directives run synchronously. Coalesce print fragments for its
        // directive log, whose sink treats each call as a separate entry.
        std::atomic_bool cancelled{false};
        std::string output;
        const auto result = execute(source, '@' + path, {[&output](std::string_view bytes) {
            constexpr std::size_t limit = rg::max_output / 4;
            output.append(bytes.substr(0, limit - output.size()));
        }, cancelled});
        if (output.size() == rg::max_output / 4) output += "\n[output truncated]";
        if (!output.empty()) write(output);
        return result;
    }
};

inline std::unique_ptr<rg::Language> make() { return std::make_unique<Console>(); }

inline void configure(rg::Registry& registry) {
    rg::register_ccamr_scripts(registry);
    registry.directive("ccamr", [](rg::DirectiveContext&, std::string_view) {
        return rg::Result{true,
            "@globals [PREFIX]  List raw globals in this pane\n"
            "@load PATH         Run a text file in this pane\n"
            "@reset             Start a fresh VM in this pane\n"
            "@tokens SOURCE     Show CCAMR lexer tokens and locations\n"
            "@ast SOURCE        Show the parsed S-expression AST\n"
            "@ir SOURCE         Lower a chunk to verified semantic IR\n"
            "@typecheck SOURCE  Check gradual type annotations\n"
            "@backends          Report CCAMR backend inventory\n"
            "@inspect           Inspect the last successful result\n"
            "@debug last-error  Show the most recent VM failure"};
    });
    registry.directive("globals", [](rg::DirectiveContext& ctx, std::string_view prefix) {
        return static_cast<Console&>(ctx.language).globals(prefix);
    });
    registry.directive("load", [](rg::DirectiveContext& ctx, std::string_view path) {
        return static_cast<Console&>(ctx.language).load(path, ctx.write);
    });
    registry.directive("reset", [](rg::DirectiveContext& ctx, std::string_view args) {
        if (!args.empty()) return rg::Result{false, "Usage: @reset"};
        static_cast<Console&>(ctx.language).reset();
        return rg::Result{true, "CCAMR pane reset"};
    });
    registry.directive("tokens", [](rg::DirectiveContext&, std::string_view source) {
        using Kind = ccamr::TokenKind;
        const auto tokens = ccamr::lex(source);
        std::string text;
        for (std::size_t i = 0; i < std::min<std::size_t>(tokens.size(), 128); ++i) {
            const auto& token = tokens[i];
            const auto pos = token.span.begin;
            text += std::to_string(pos.line) + ':' + std::to_string(pos.column) + ' ';
            text += ccamr::to_string(token.kind);
            if (token.kind == Kind::name || token.kind == Kind::number || token.kind == Kind::string)
                text += "  " + preview(token.text, 80);
            text += '\n';
        }
        if (tokens.size() > 128) text += "[additional tokens omitted]";
        return rg::Result{true, std::move(text)};
    });
    registry.directive("ast", [](rg::DirectiveContext&, std::string_view source) {
        return rg::Result{true, preview(ccamr::sexpr::serialize(ccamr::parse(source)), 8192)};
    });
    registry.directive("ir", [](rg::DirectiveContext&, std::string_view source) {
        auto module = ccamr::ir::lower(ccamr::parse(source));
        ccamr::ir::verify_or_throw(module);
        return rg::Result{true, preview(ccamr::ir::format_module(module), 8192)};
    });
    registry.directive("typecheck", [](rg::DirectiveContext&, std::string_view source) {
        ccamr::typing::check(ccamr::parse(source));
        return rg::Result{true, "Type check passed"};
    });
    registry.directive("backends", [](rg::DirectiveContext&, std::string_view args) {
        if (!args.empty()) return rg::Result{false, "Usage: @backends"};
        std::string text = "Pane evaluator: reference_vm\n";
        for (const auto& backend : ccamr::backend_inventory()) {
            text += ccamr::to_string(backend.backend);
            text += " (";
            text += ccamr::to_string(backend.readiness);
            text += "): " + backend.detail + '\n';
        }
        return rg::Result{true, std::move(text)};
    });
}

}  // namespace ccamr_console
