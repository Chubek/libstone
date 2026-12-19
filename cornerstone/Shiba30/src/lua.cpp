#include "shiba30.h"
#include <ccamr/vm.hpp>
#include <cstdio>

namespace {
using namespace ccamr;
struct Bridge {
    const sh_script_data *data;
    sh_write write;
    void *user;
    Bridge *previous;
    static thread_local Bridge *current;
    Bridge(const sh_script_data *d, sh_write w, void *u)
        : data(d), write(w), user(u), previous(current) {
        current = this;
    }
    ~Bridge() { current = previous; }
};
thread_local Bridge *Bridge::current;
Value output(State &, std::span<const Value> args, Span) {
    auto b = Bridge::current;
    auto s = args.empty() ? nullptr : args[0].as_string();
    if (!s || !b->write(b->user, s->data(), s->size()))
        throw std::runtime_error("Lua writer failed");
    return {};
}
template <bool text> Value lookup(State &, std::span<const Value> args, Span) {
    auto n = args.empty() ? nullptr : args[0].as_integer();
    sh_node node;
    if (!n || *n < 0 || *n >= SH_NONE || !sh_get(Bridge::current->data->context, SH_AST, *n, &node))
        return {};
    return Value(std::string(text ? node.text : node.kind));
}
} // namespace
int sh_lua(const char *script, const sh_script_data *d, sh_write write, void *user, char *error,
           size_t n) {
    if (!script || !d || !write) return 0;
    try {
        Bridge b(d, write, user);
        ccamr::State st;
        if (!st.register_function("__ccamr.host.write", &output) ||
            !st.register_function("shiba_kind", &lookup<false>) ||
            !st.register_function("shiba_text", &lookup<true>) ||
            !st.set_global("shiba_count", ccamr::Value(int64_t(sh_count(d->context, SH_AST)))) ||
            !st.set_global("shiba_line", ccamr::Value(int64_t(d->line))) ||
            !st.set_global("shiba_file", ccamr::Value(std::string(d->file ? d->file : ""))) ||
            !st.set_global("shiba_argument",
                           ccamr::Value(std::string(d->argument ? d->argument : ""))) ||
            !st.set_global("shiba_data", ccamr::Value(std::string(d->data ? d->data : "",
                                                                  d->data ? d->size : 0))) ||
            !st.set_global("shiba_source", ccamr::Value(std::string(d->source ? d->source : ""))))
            throw std::runtime_error("CCAMR global limit exceeded");
        ccamr::run(st, std::string("local "
                                   "shiba={data=shiba_data,source=shiba_source,file=shiba_file,"
                                   "line=shiba_line,argument=shiba_argument,"
                                   "count=shiba_count,kind=shiba_kind,text=shiba_text}\n") +
                           script);
        return 1;
    } catch (const std::exception &e) {
        if (error && n) std::snprintf(error, n, "%s", e.what());
    } catch (...) {
        if (error && n) std::snprintf(error, n, "Lua execution failed");
    }
    return 0;
}
