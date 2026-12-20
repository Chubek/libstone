#include "lshiba30pp.hpp"
#include "macros.hpp"
#include "shiba30_pp.h"

namespace {
using namespace ccamr;
constexpr auto macrosKey = "shiba30.binding.preprocessor";

using Args = std::span<const Value>;

string macroName(string_view name) {
    auto tokens = tokenize(name);
    require(tokens.size() == 1 && tokens[0].kind == ident && tokens[0].s == name,
            "expected one macro identifier");
    return tokens[0].s;
}

string macroHead(string_view name, const string_view *parameters) {
    string head = macroName(name);
    if (parameters) {
        require(parameters->find_first_of("()\r\n") == string_view::npos &&
                    parameters->find('\0') == string_view::npos,
                "expected a comma-separated macro parameter list");
        auto tokens = tokenize(*parameters);
        for (const auto &token : tokens)
            require(token.kind == ident || token.is(",") || token.is("..."),
                    "invalid macro parameter list");
        head += "(" + pp::spell(tokens) + ")";
    }
    return head;
}

void checkReplacement(string_view text) {
    require(text.size() <= limit && text.find_first_of("\r\n") == string_view::npos &&
                text.find('\0') == string_view::npos,
            "macro replacement must be one line without NUL bytes");
}

int addDefinition(sh_context *ctx, const char *name, const string_view *parameters,
                  const char *replacement) {
    return ctx && ctx->protect([&] {
        require(name && replacement, "macro name and replacement are required");
        checkReplacement(replacement);
        const auto head = macroHead(name, parameters);
        if (ctx->activeMacros) {
            ctx->activeMacros->define(tokenize(head + " " + replacement));
            return;
        }
        require(!ctx->running, "configuration locked during compilation or callbacks");
        const auto definition = head + "=" + replacement;
        if (!sh_define(ctx, definition.c_str())) throw std::runtime_error(sh_error(ctx));
    });
}

pp::Macros &macros(State &state) {
    return *reinterpret_cast<pp::Macros *>(*state.find_value(macrosKey)->as_light_userdata());
}

void arity(Args args, size_t count, Span where, const char *signature) {
    if (args.size() != count) throw Error(where, string("expected lshiba30pp.") + signature);
}

const string &text(const Value &value, Span where) {
    auto bytes = value.as_string();
    if (!bytes || bytes->find('\0') != string::npos)
        throw Error(where, "expected source text without NUL bytes");
    return *bytes;
}

template <bool Function> Value define(State &state, Args args, Span where) {
    arity(args, Function ? 3 : 2, where,
          Function ? "define_function(name, parameters, replacement)"
                   : "define_object(name, replacement)");
    const auto &name = text(args[0], where);
    const auto &replacement = text(args.back(), where);
    try {
        string_view parameters = Function ? string_view(text(args[1], where)) : string_view{};
        checkReplacement(replacement);
        auto head = macroHead(name, Function ? &parameters : nullptr);
        macros(state).define(tokenize(head + " " + replacement));
    } catch (const std::exception &error) {
        throw Error(where, error.what());
    }
    return {};
}

template <bool Remove> Value macroQuery(State &state, Args args, Span where) {
    arity(args, 1, where, Remove ? "undef(name)" : "defined(name)");
    try {
        auto name = macroName(text(args[0], where));
        if constexpr (Remove) return Value(macros(state).undefine(name));
        return Value(macros(state).defined(name));
    } catch (const std::exception &error) {
        throw Error(where, error.what());
    }
}

Value expand(State &state, Args args, Span where) {
    arity(args, 1, where, "expand(source)");
    try {
        auto tokens = tokenize(text(args[0], where));
        auto line = state.get_global("shiba_line");
        if (const auto *value = line.as_integer(); value && *value > 0)
            for (auto &token : tokens)
                token.line += static_cast<size_t>(*value) - 1;
        return Value(pp::spell(macros(state).expand(tokens)));
    } catch (const std::exception &error) {
        throw Error(where, error.what());
    }
}
}

int sh_define_object(sh_context *ctx, const char *name, const char *replacement) {
    return addDefinition(ctx, name, nullptr, replacement);
}

int sh_define_function(sh_context *ctx, const char *name, const char *parameters,
                       const char *replacement) {
    if (!parameters) return sh_fail(ctx, "macro parameter list is required");
    string_view list(parameters);
    return addDefinition(ctx, name, &list, replacement);
}

int sh_pp_defined(sh_context *ctx, const char *name, int *present) {
    return ctx && ctx->protect([&] {
        require(ctx->activeMacros, "no active preprocessor");
        require(name && present, "macro name and output required");
        *present = ctx->activeMacros->defined(macroName(name));
    });
}

int sh_pp_undef(sh_context *ctx, const char *name) {
    return ctx && ctx->protect([&] {
        require(ctx->activeMacros, "no active preprocessor");
        require(name, "macro name required");
        ctx->activeMacros->undefine(macroName(name));
    });
}

int sh_pp_expand(sh_context *ctx, const char *source, size_t line, sh_write write, void *user) {
    return ctx && ctx->protect([&] {
        require(ctx->activeMacros, "no active preprocessor");
        require(source && line && write, "source, logical line and writer required");
        checkReplacement(source);
        auto tokens = tokenize(source);
        for (auto &token : tokens) token.line = line;
        auto result = pp::spell(ctx->activeMacros->expand(tokens));
        ctx->check(write(user, result.data(), result.size()), "macro expansion writer failed");
    });
}

int sh_macro_defined(sh_context *ctx, const char *name, int *result) {
    return sh_pp_defined(ctx, name, result);
}

int sh_macro_undef(sh_context *ctx, const char *name) {
    return sh_pp_undef(ctx, name);
}

int sh_macro_expand(sh_context *ctx, const char *source, sh_write write, void *writer) {
    return sh_pp_expand(ctx, source, 1, write, writer);
}

bool shiba_lua::bind_preprocessor(State &state, const sh_context *ctx, NativeFn writer) {
    if (!ctx || !ctx->activeMacros) return false;
    constexpr auto table = "__shiba30_pp_bindings.";
    require(state.register_value(macrosKey, Value(LightUserdata{
                                              reinterpret_cast<std::uintptr_t>(ctx->activeMacros)})) &&
                state.register_function(string(table) + "define_object", &define<false>) &&
                state.register_function(string(table) + "define_function", &define<true>) &&
                state.register_function(string(table) + "undef", &macroQuery<true>) &&
                state.register_function(string(table) + "defined", &macroQuery<false>) &&
                state.register_function(string(table) + "expand", &expand) &&
                state.register_function(string(table) + "write", writer),
            "could not initialize lshiba30pp bindings");
    return true;
}
