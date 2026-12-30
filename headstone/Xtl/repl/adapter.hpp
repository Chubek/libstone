#pragma once

#include <replgen/xtl.hpp>

#include "../tools/xtlsh_capture.hpp"
#include "../tools/xtlsh_syntax.hpp"

#include <array>
#include <sstream>
#include <utility>

namespace ixtl_shell {

using std::string_view;
using replgen::Analysis;
using replgen::ParseState;
using replgen::Range;
using replgen::Result;

inline const char* executable = "ixtl";
inline bool interactive = false;

inline void initialize(int argc, char** argv) {
    executable = argc > 0 ? argv[0] : "ixtl";
    Tcl_FindExecutable(executable);
    interactive = isatty(STDIN_FILENO);
    for (int i = 1; i < argc; ++i) {
        const string_view option = argv[i];
        if (option == "--eval" || option == "--check") {
            interactive = false;
        } else if (option == "--plugin" || option == "--history-db") {
            ++i;
        } else if (option == "--directive") {
            i += 3;
        }
    }
}

inline string_view text(Xtl_Obj* object) {
    if (!object) return {};
    int size;
    const auto* bytes = Xtl_GetStringFromObj(object, &size);
    return bytes ? string_view(bytes, static_cast<std::size_t>(size)) : string_view{};
}

inline std::string display(string_view value) {
    if (value.size() <= replgen::max_output) return std::string(value);
    constexpr string_view marker = "\n[truncated]";
    auto end = replgen::max_output - marker.size();
    while (!replgen::boundary(value, end)) --end;
    return std::string(value.substr(0, end)).append(marker);
}

struct RestoreState {
    Xtl_Interp* interp;
    Tcl_InterpState state;
    explicit RestoreState(Xtl_Interp* ip) : interp(ip), state(Tcl_SaveInterpState(ip, TCL_OK)) {
        if (!state) throw std::runtime_error("cannot save Xtl interpreter state");
    }
    ~RestoreState() { Tcl_RestoreInterpState(interp, state); }
    RestoreState(const RestoreState&) = delete;
    RestoreState& operator=(const RestoreState&) = delete;
};

inline void parse_nodes(Xtl_Interp* ip, string_view source, Range region, Analysis& analysis,
                        unsigned depth = 0) {
    const auto* base = source.data();
    auto offset = region.begin;
    while (offset < region.end) {
        Tcl_Parse parse{};
        const int status = Tcl_ParseCommand(ip, base + offset, region.end - offset, 0, &parse);
        const std::unique_ptr<Tcl_Parse, decltype(&Tcl_FreeParse)> tokens(&parse, Tcl_FreeParse);
        if (status != TCL_OK) {
            if (depth == 0) {
                analysis.state = parse.incomplete ? ParseState::incomplete : ParseState::invalid;
                analysis.diagnostic = text(Tcl_GetObjResult(ip));
            }
            return;
        }
        const auto start = static_cast<std::size_t>(parse.commandStart - base);
        const auto end = start + parse.commandSize;
        if (parse.numWords) analysis.nodes.push_back({{start, end}, "command"});
        for (Tcl_Size i = 0; i < parse.numTokens; ++i) {
            const auto& token = parse.tokenPtr[i];
            const auto begin = static_cast<std::size_t>(token.start - base);
            const auto stop = begin + token.size;
            switch (token.type) {
            case TCL_TOKEN_WORD:
            case TCL_TOKEN_SIMPLE_WORD:
            case TCL_TOKEN_EXPAND_WORD:
                analysis.nodes.push_back({{begin, stop}, "word"});
                break;
            case TCL_TOKEN_COMMAND:
                if (token.size >= 2 && depth < 16)
                    parse_nodes(ip, source, {begin + 1, stop - 1}, analysis, depth + 1);
                break;
            }
        }
        if (end <= offset) break;
        offset = end;
    }
}

inline bool completion_byte(char ch) {
    return xtlsh::name_byte(ch) || ch == '-' || ch == '.';
}

class Language final : public replgen::Language {
public:
    Language() : interp_(Tcl_CreateInterp(), delete_interp) {
        if (!interp_) throw std::runtime_error("cannot create Xtl interpreter");
        Tcl_Preserve(interp_.get());
        if (xtlsh_set_startup_vars(interp_.get(), executable, 0, nullptr, interactive) != XTL_OK)
            throw std::runtime_error("cannot initialize Xtl shell variables");
        Tcl_GetCommandInfo(interp_.get(), "::info", &info_);
    }

    Analysis analyze(string_view source) override {
        Analysis analysis;
        if (source.find('\0') != source.npos) {
            analysis.diagnostic = "NUL in Xtl source";
            return analysis;
        }
        const RestoreState saved(interp_.get());
        const xtlsh::Syntax syntax(source);
        analysis.state = ParseState::complete;
        parse_nodes(interp_.get(), source, {0, source.size()}, analysis);
        // The compatibility parser exposes token spans; the evaluator's
        // completeness check also handles continuations at the buffer end.
        if (analysis.state != ParseState::invalid && !Tcl_CommandComplete(std::string(source).c_str())) {
            analysis.state = ParseState::incomplete;
            if (analysis.diagnostic.empty()) analysis.diagnostic = "incomplete Xtl command";
        }
        if (analysis.state == ParseState::incomplete) {
            const auto line = source.substr(source.find_last_of('\n') + 1);
            const auto indent = std::min(line.find_first_not_of(' '), line.size());
            analysis.indent = static_cast<unsigned>(std::min<std::size_t>(indent + 2, 64));
        }
        static constexpr std::array roles{
            replgen::Role::punctuation, replgen::Role::keyword, replgen::Role::comment,
            replgen::Role::literal, replgen::Role::name, replgen::Role::literal,
            replgen::Role::punctuation, replgen::Role::punctuation,
        };
        for (std::size_t begin = 0; begin < source.size();) {
            auto end = begin + 1;
            while (end < source.size() && syntax.roles[end] == syntax.roles[begin]) ++end;
            if (syntax.roles[begin] != xtlsh::Token::text)
                analysis.highlights.push_back({{begin, end}, roles[static_cast<std::size_t>(syntax.roles[begin])]});
            begin = end;
        }
        for (std::size_t i = 0; i < source.size(); ++i) {
            const auto close = syntax.pairs[i];
            if (close != xtlsh::Syntax::none && i < close)
                analysis.pairs.push_back({{i, i + 1}, {close, close + 1}});
        }
        return analysis;
    }

    std::vector<replgen::Candidate> complete(string_view source, std::size_t caret) override {
        if (!replgen::boundary(source, caret)) return {};
        const auto before = source.substr(0, caret);
        auto start = caret;
        auto end = caret;
        while (start && completion_byte(source[start - 1])) --start;
        while (end < source.size() && completion_byte(source[end])) ++end;
        const auto prefix = before.substr(start);
        const xtlsh::Syntax syntax(before);
        const auto marked_variable = [&](std::size_t index) {
            return source[index] == '$' && syntax.roles[index] == xtlsh::Token::variable;
        };
        const bool variable = (start && marked_variable(start - 1)) ||
            (start >= 2 && source[start - 1] == '{' && marked_variable(start - 2));
        const bool command = start < caret && syntax.roles[start] == xtlsh::Token::command;
        if (!variable && !command) return {};
        const RestoreState saved(interp_.get());
        const auto pattern = std::string(prefix) + '*';
        if (call_info(variable ? "vars" : "commands", pattern) != TCL_OK) return {};
        Tcl_Size count;
        Xtl_Obj** elements;
        if (Tcl_ListObjGetElements(interp_.get(), Tcl_GetObjResult(interp_.get()), &count, &elements) != TCL_OK)
            return {};
        std::vector<replgen::Candidate> candidates;
        for (Tcl_Size i = 0; i < count; ++i) {
            const auto name = text(elements[i]);
            if (name.starts_with(prefix) && std::all_of(name.begin(), name.end(), completion_byte))
                candidates.push_back({{start, end}, std::string(name), std::string(name), 50});
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const auto& a, const auto& b) { return a.text < b.text; });
        return candidates;
    }

    Result evaluate(string_view source, const replgen::Execution& context) override {
        return run(context, [&] { return Tcl_EvalEx(interp_.get(), source.data(), source.size(), 0); });
    }

    Result inspect() override { return {true, last_result_}; }

    Result error_info() const {
        return {true, last_error_.empty() ? "No Xtl evaluation error recorded" : last_error_};
    }

    Result debug(string_view command) override {
        if (command == "last-error") return error_info();
        if (command.empty() || command == "help")
            return {true, "@debug last-error — show the most recent Tcl return options"};
        return {false, "Unknown debug command; try @debug help"};
    }

    Result reset() {
        Language fresh;
        interp_.swap(fresh.interp_);
        info_ = fresh.info_;
        last_result_.clear();
        last_error_.clear();
        return {true, "Xtl pane reset"};
    }

    Result source_file(string_view path, const replgen::Execution& context) {
        if (path.empty() || path.find('\0') != path.npos) return {false, "usage: @source PATH"};
        const std::string filename(path);
        return run(context, [&] { return Tcl_EvalFile(interp_.get(), filename.c_str()); });
    }

    Result info(string_view subcommand, string_view arg) {
        const RestoreState saved(interp_.get());
        const auto status = call_info(subcommand, arg);
        return {status == TCL_OK, display(text(Tcl_GetObjResult(interp_.get())))};
    }

    Result ast(string_view source) {
        if (source.empty()) return {false, "usage: @ast SCRIPT"};
        const auto analysis = replgen::checked_analysis(*this, source);
        if (analysis.state != ParseState::complete) return {false, analysis.diagnostic};
        std::ostringstream result;
        for (const auto& node : analysis.nodes)
            result << node.kind << " [" << node.range.begin << ", " << node.range.end << ")\n";
        return {true, display(result.str())};
    }

    Result il(string_view argument, bool procedure) {
        if (argument.empty() || argument.find('\0') != argument.npos)
            return {false, procedure ? "usage: @il-proc NAME" : "usage: @il SCRIPT"};
        const RestoreState saved(interp_.get());
        const std::string input(argument);
        std::array<char, 512> diagnostic{};
        const auto compile = procedure ? Xtl_CompileProc : Xtl_CompileScript;
        const std::unique_ptr<Xtl_ILUnit, decltype(&Xtl_FreeUnit)> unit(
            compile(interp_.get(), input.c_str(), diagnostic.data(), static_cast<int>(diagnostic.size())),
            Xtl_FreeUnit);
        if (!unit) return {false, diagnostic[0] ? diagnostic.data() : "cannot lower to Xtl IL"};
        const auto needed = Xtl_DumpUnit(unit.get(), nullptr, 0);
        if (needed < 0) return {false, "cannot print Xtl IL"};
        const auto length = std::min(static_cast<std::size_t>(needed), replgen::max_output);
        std::string output(length + 1, '\0');
        Xtl_DumpUnit(unit.get(), output.data(), static_cast<int>(output.size()));
        output.resize(length);
        if (length != static_cast<std::size_t>(needed)) output += '\n';
        return {true, display(output)};
    }

private:
    static void delete_interp(Xtl_Interp* interp) {
        Tcl_DeleteInterp(interp);
        Tcl_Release(interp);
    }

    int call_info(string_view subcommand, string_view arg) {
        // The builtin enumerates names without invoking user code, even when
        // the pane has renamed or redefined the public `info` command.
        if (!info_.isNativeObjectProc || !info_.objProc || Tcl_InterpDeleted(interp_.get()))
            throw std::runtime_error("native Xtl info is unavailable");
        const auto object = [](string_view word) {
            return std::unique_ptr<Xtl_Obj, decltype(&Xtl_DecrRefCount)>(
                Xtl_NewStringObj(word.empty() ? "" : word.data(), static_cast<int>(word.size())),
                Xtl_DecrRefCount);
        };
        const auto command = object("info");
        const auto sub = object(subcommand);
        const auto value = object(arg);
        Xtl_Obj* argv[] = {command.get(), sub.get(), value.get()};
        if (!command || !sub || !value) throw std::runtime_error("cannot allocate Xtl arguments");
        return info_.objProc(info_.objClientData, interp_.get(), arg.empty() ? 2 : 3, argv);
    }

    template<class Eval>
    Result run(const replgen::Execution& context, Eval eval) {
        if (context.cancelled) return {false, "Cancelled"};
        xtlsh::Capture capture(replgen::max_output);
        const int code = eval();
        auto result = display(text(Tcl_GetObjResult(interp_.get())));
        if (code == TCL_OK) {
            last_result_ = result;
        } else {
            auto* options = Tcl_GetReturnOptions(interp_.get(), code);
            Tcl_IncrRefCount(options);
            const std::unique_ptr<Tcl_Obj, decltype(&Tcl_DecrRefCount)> release(options, Tcl_DecrRefCount);
            last_error_ = display(text(options));
            if (result.empty()) result = "Xtl completion code " + std::to_string(code);
        }
        auto output = capture.finish();
        if (!output.empty()) context.write(display(output));
        return {code == TCL_OK, std::move(result)};
    }

    std::unique_ptr<Xtl_Interp, decltype(&delete_interp)> interp_;
    Tcl_CmdInfo info_{};
    std::string last_result_, last_error_;
};

inline std::unique_ptr<replgen::Language> make() { return std::make_unique<Language>(); }

inline void configure(replgen::Registry& registry) {
    replgen::register_xtl_scripts(registry);
    registry.script("xtl", "list-length", "llength $repl_args");
    registry.script("xtl", "dict-keys", "dict keys $repl_args");
    registry.script("xtl", "xtl-version", "info patchlevel");

    for (const string_view name : {"commands", "procs", "vars", "body", "args"}) {
        registry.directive(std::string(name), [name](auto& context, string_view arg) {
            return static_cast<Language&>(context.language).info(name, arg);
        });
    }
    registry.directive("source", [](auto& context, string_view path) {
        return static_cast<Language&>(context.language).source_file(path, {context.write, context.cancelled});
    });
    registry.directive("error", [](auto& context, string_view) {
        return static_cast<Language&>(context.language).error_info();
    });
    registry.directive("reset", [](auto& context, string_view args) {
        if (!args.empty()) return Result{false, "usage: @reset"};
        return static_cast<Language&>(context.language).reset();
    });
    registry.directive("ast", [](auto& context, string_view script) {
        return static_cast<Language&>(context.language).ast(script);
    });
    registry.directive("il", [](auto& context, string_view script) {
        return static_cast<Language&>(context.language).il(script, false);
    });
    registry.directive("il-proc", [](auto& context, string_view proc) {
        return static_cast<Language&>(context.language).il(proc, true);
    });
}

} // namespace ixtl_shell
