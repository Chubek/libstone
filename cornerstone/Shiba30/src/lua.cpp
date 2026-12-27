#include "lshiba30.hpp"
#include "lshiba30pp.hpp"
#include "lua_library.hpp"
#include "shiba30.h"
#include "shiba30_policy.h"
#include <ccamr/vm.hpp>
#include <cstdio>
#include <iterator>
#include <limits>

namespace {
using namespace ccamr;
constexpr auto bridge_key = "shiba30.writer";
constexpr auto writer_error = "Lua writer failed";

struct Bridge {
    const sh_script_data *data;
    sh_write write;
    void *user;
    bool failed = false;
};

Bridge &bridge(State &st) {
    return *reinterpret_cast<Bridge *>(
        static_cast<std::uintptr_t>(*st.find_value(bridge_key)->as_light_userdata()));
}

Value output(State &st, std::span<const Value> args, Span where) {
    if (args.size() != 1 || !args[0].is_string())
        throw Error(where, "Lua output expects one string");
    auto &b = bridge(st);
    const auto &s = *args[0].as_string();
    if (!b.failed) {
        try {
            if (b.write(b.user, s.data(), s.size())) return {};
        } catch (...) {
        }
        b.failed = true;
    }
    throw Error(where, writer_error);
}

template <bool text> Value lookup(State &st, std::span<const Value> args, Span) {
    std::int64_t id;
    sh_node node;
    if (!args.empty() && tointeger(args[0], id) && id >= 0 && id < SH_NONE &&
        sh_get(bridge(st).data->context, SH_AST, static_cast<sh_id>(id), &node))
        return Value(std::string(text ? node.text : node.kind));
    return {};
}

void report(char *error, size_t n, const char *message) {
    if (error && n) std::snprintf(error, n, "%s", *message ? message : "Lua execution failed");
}
} // namespace
int sh_lua(const char *script, const sh_script_data *d, sh_write write, void *user, char *error,
           size_t n) {
    if (error && n) *error = '\0';
    if (!script || !d || !write || (!d->data && d->size)) {
        report(error, n, "invalid Lua adapter arguments");
        return 0;
    }
    if (d->context && !sh_policy_allows(d->context, SH_ALLOW_SCRIPTS)) {
        report(error, n, "scripts denied by trust policy");
        return 0;
    }
    if (d->line > std::numeric_limits<std::int64_t>::max()) {
        report(error, n, "Lua source line exceeds the integer range");
        return 0;
    }
    Bridge b{d, write, user};
    const char *file = d->file && *d->file ? d->file : "Lua script";
    try {
        shiba_lua::Libraries libraries(d->context);
        State st;
        shiba_lua::bind_readonly(st, d->context);
        libraries.bind(st, "__shiba30_bindings");
        if (shiba_lua::bind_preprocessor(st, d->context, &output))
            libraries.bind(st, "__shiba30_pp_bindings");
        const Value bridge_handle(LightUserdata{reinterpret_cast<std::uintptr_t>(&b)});
        if (!st.register_value(bridge_key, bridge_handle) ||
            !st.register_function(stdlib::detail::kHostWrite, &output) ||
            !st.register_function("__shiba30_bindings.write", &output) ||
            !st.register_function("shiba_kind", &lookup<false>) ||
            !st.register_function("shiba_text", &lookup<true>) ||
            !st.set_global("shiba_count", Value(std::int64_t(sh_count(d->context, SH_AST)))) ||
            !st.set_global("shiba_line", Value(std::int64_t(d->line))) ||
            !st.set_global("shiba_file", Value(std::string(d->file ? d->file : ""))) ||
            !st.set_global("shiba_argument", Value(std::string(d->argument ? d->argument : ""))) ||
            !st.set_global("shiba_data", Value(std::string(d->data ? d->data : "", d->size))) ||
            !st.set_global("shiba_source", Value(std::string(d->source ? d->source : ""))))
            throw std::runtime_error("could not initialize Lua script bindings");

        // Keep the binding lexical without moving the user's source positions.
        auto chunk = parse(script, st.limits());
        auto prelude = parse(
            "local lshiba30=__shiba30_bindings; __shiba30_bindings=nil; "
            "lshiba30.data, lshiba30.argument = shiba_data, shiba_argument; "
            "local lshiba30pp=__shiba30_pp_bindings; __shiba30_pp_bindings=nil; "
            "if lshiba30pp then "
            "lshiba30pp.data, lshiba30pp.argument, lshiba30pp.file, lshiba30pp.line, lshiba30pp.source"
            " = shiba_data, shiba_argument, shiba_file, shiba_line, shiba_source end; "
            "local shiba={data=shiba_data,source=shiba_source,file=shiba_file,"
            "line=shiba_line,argument=shiba_argument,"
            "count=shiba_count,kind=shiba_kind,text=shiba_text}");
        chunk.body.statements.insert(chunk.body.statements.begin(),
                                     std::make_move_iterator(prelude.body.statements.begin()),
                                     std::make_move_iterator(prelude.body.statements.end()));
        auto program = compile(chunk, st.limits());
        program.source_name = std::string(d->file && *d->file ? "@" : "=") + file;
        VM(st.limits()).execute(st, program);
        if (!b.failed) return 1;
        report(error, n, writer_error);
    } catch (const Error &e) {
        if (b.failed) {
            report(error, n, writer_error);
        } else if (error && n) {
            if (e.trace().empty()) {
                std::snprintf(error, n, "%s:%zu:%zu: %s", file, e.reported_line(),
                              e.where().begin.column, e.what());
            } else {
                report(error, n, e.lua_message());
            }
        }
    } catch (const std::exception &e) {
        report(error, n, b.failed ? writer_error : e.what());
    } catch (...) {
        report(error, n, b.failed ? writer_error : "Lua execution failed");
    }
    return 0;
}
