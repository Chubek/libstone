#include "shiba30.h"
#include "shiba30_policy.h"
#include "shiba30_semantic.h"
#include "shiba30_diag.h"
#include <tcl.h>
#include <cstdio>
#include <cstdint>
#include <exception>
#include <limits>
#include <memory>
#include <string>
#include <string_view>

namespace {
constexpr auto writer_error = "Tcl writer failed";

struct Bridge {
    const sh_script_data *data;
    sh_write write;
    void *user;
    Tcl_ObjCmdProc *channel_puts = nullptr;
    ClientData channel_data = nullptr;
    Tcl_ObjCmdProc *channel_command = nullptr;
    ClientData channel_command_data = nullptr;
    bool failed = false;

    bool emit(const char *bytes, size_t size) noexcept {
        if (!failed) {
            try {
                if (write(user, bytes, size)) return true;
            } catch (...) {
            }
            failed = true;
        }
        return false;
    }
};

bool set_result(Xtl_Interp *i, const char *text) {
    auto value = Xtl_NewStringObj(text, -1);
    if (!value) return false;
    Xtl_SetObjResult(i, value);
    Xtl_DecrRefCount(value);
    return true;
}

int fail(Xtl_Interp *i, const char *message) {
    set_result(i, message);
    return XTL_ERROR;
}

std::string_view bytes(Xtl_Obj *value) {
    int size;
    const char *text = Xtl_GetStringFromObj(value, &size);
    return {text, static_cast<size_t>(size)};
}

int output(void *ctx, Xtl_Interp *i, int argc, Xtl_Obj *const *argv) {
    auto &b = *static_cast<Bridge *>(ctx);
    const bool nonewline = argc > 2 && bytes(argv[1]) == "-nonewline";
    const int first = 1 + nonewline;
    if (argc - first < 1 || argc - first > 2) {
        Tcl_WrongNumArgs(i, 1, argv, "?-nonewline? ?channelId? string");
        return XTL_ERROR;
    }
    if (argc - first == 2) {
        const auto channel = bytes(argv[first]);
        if (channel.find('\0') != std::string_view::npos)
            return fail(i, "invalid Tcl output channel name");
        if (channel != "stdout")
            return b.channel_puts(b.channel_data, i, argc, argv);
    }
    const auto text = bytes(argv[argc - 1]);
    if (!b.emit(text.data(), text.size()) || (!nonewline && !b.emit("\n", 1)))
        return fail(i, writer_error);
    Xtl_ResetResult(i);
    return XTL_OK;
}

int channel(void *ctx, Xtl_Interp *i, int argc, Xtl_Obj *const *argv) {
    auto &b = *static_cast<Bridge *>(ctx);
    if (argc > 1) {
        const auto subcommand = bytes(argv[1]);
        // Xtl accepts unambiguous abbreviations for channel subcommands.
        if (subcommand == "pu" || subcommand == "put" || subcommand == "puts")
            return output(ctx, i, argc - 1, argv + 1);
    }
    return b.channel_command(b.channel_command_data, i, argc, argv);
}

template <bool text> int lookup(void *ctx, Xtl_Interp *i, int argc, Xtl_Obj *const *argv) {
    auto &b = *static_cast<Bridge *>(ctx);
    Tcl_WideInt id;
    sh_node node;
    if (argc != 2) {
        Tcl_WrongNumArgs(i, 1, argv, "id");
        return XTL_ERROR;
    }
    if (Tcl_GetWideIntFromObj(i, argv[1], &id) != TCL_OK) return XTL_ERROR;
    if (id < 0 || id >= SH_NONE ||
        !sh_get(b.data->context, SH_AST, static_cast<sh_id>(id), &node))
        return fail(i, "Shiba AST node ID out of range");
    return set_result(i, text ? node.text : node.kind) ? XTL_OK : fail(i, "out of memory");
}

using Obj = std::unique_ptr<Xtl_Obj, decltype(&Xtl_DecrRefCount)>;
Obj owned(Xtl_Obj *value) { return Obj(value, Xtl_DecrRefCount); }

bool append(Xtl_Interp *i, Xtl_Obj *list, const char *text) {
    auto item = owned(Xtl_NewStringObj(text ? text : "", -1));
    return item && Xtl_ListObjAppendElement(i, list, item.get()) == XTL_OK;
}
bool field(Xtl_Interp *i, Xtl_Obj *list, const char *key, const char *value) {
    return append(i, list, key) && append(i, list, value);
}
bool number(Xtl_Interp *i, Xtl_Obj *list, const char *key, std::uint64_t value) {
    return field(i, list, key, std::to_string(value).c_str());
}

enum class Query { status, revision, declaration, type, visible, diag_count, diag };
template <Query Q> int query(void *ctx, Xtl_Interp *i, int argc, Xtl_Obj *const *argv) {
    try {
        auto &b = *static_cast<Bridge *>(ctx);
        const auto *context = b.data->context;
        constexpr bool no_id = Q == Query::status || Q == Query::revision || Q == Query::diag_count;
        if (argc != (no_id ? 1 : 2)) {
            Tcl_WrongNumArgs(i, 1, argv, no_id ? "" : "id");
            return XTL_ERROR;
        }
        if constexpr (Q == Query::status)
            return set_result(i, std::to_string(sh_semantic_status(context)).c_str()) ? XTL_OK : XTL_ERROR;
        if constexpr (Q == Query::revision)
            return set_result(i, std::to_string(sh_semantic_revision(context)).c_str()) ? XTL_OK : XTL_ERROR;
        if constexpr (Q == Query::diag_count)
            return set_result(i, std::to_string(sh_diag_count(context)).c_str()) ? XTL_OK : XTL_ERROR;

        Tcl_WideInt raw;
        if (Tcl_GetWideIntFromObj(i, argv[1], &raw) != TCL_OK) return XTL_ERROR;
        if (raw < 0) return fail(i, "Shiba query index out of range");
        if constexpr (Q == Query::diag) {
            if (static_cast<std::uint64_t>(raw) > std::numeric_limits<size_t>::max())
                return set_result(i, "") ? XTL_OK : XTL_ERROR;
        } else {
            if (static_cast<std::uint64_t>(raw) >= SH_NONE)
                return set_result(i, "") ? XTL_OK : XTL_ERROR;
        }
        auto id = static_cast<sh_id>(raw);
        if constexpr (Q == Query::declaration) {
            auto declaration = sh_semantic_declaration(context, id);
            return set_result(i, declaration == SH_NONE ? "" : std::to_string(declaration).c_str())
                ? XTL_OK : XTL_ERROR;
        }
        auto *raw_list = Tcl_NewListObj(0, nullptr);
        if (raw_list) Tcl_IncrRefCount(raw_list);
        auto list = owned(raw_list);
        if (!list) return fail(i, "out of memory");
        if constexpr (Q == Query::type) {
            sh_semantic_type type{};
            if (sh_semantic_type_at(context, id, &type)) {
                if (!field(i, list.get(), "spelling", type.spelling) ||
                    !number(i, list.get(), "pointers", type.pointers) ||
                    !number(i, list.get(), "is_unsigned", type.is_unsigned != 0) ||
                    !number(i, list.get(), "read_only", type.read_only != 0) ||
                    !number(i, list.get(), "has_extent", type.has_extent != 0) ||
                    (type.has_extent && !number(i, list.get(), "extent", type.extent)))
                    return fail(i, "could not construct semantic type");
            }
        }
        if constexpr (Q == Query::visible) {
            for (size_t j = 0, count = sh_semantic_visible_count(context, id); j < count; ++j)
                if (!append(i, list.get(), sh_semantic_visible_at(context, id, j)))
                    return fail(i, "could not construct visible symbols");
        }
        if constexpr (Q == Query::diag) {
            sh_diag_record d{};
            if (sh_diag_at(context, static_cast<size_t>(raw), &d)) {
                if (!field(i, list.get(), "code", d.code) ||
                    !field(i, list.get(), "message", d.message) ||
                    !number(i, list.get(), "severity", d.severity) ||
                    !number(i, list.get(), "has_span", d.has_span != 0) ||
                    !field(i, list.get(), "file", d.file) ||
                    !number(i, list.get(), "begin", d.begin) ||
                    !number(i, list.get(), "end", d.end) ||
                    !number(i, list.get(), "line", d.line) ||
                    !number(i, list.get(), "byte_column", d.byte_column) ||
                    !field(i, list.get(), "logical_file", d.logical_file) ||
                    !number(i, list.get(), "logical_line", d.logical_line))
                    return fail(i, "could not construct diagnostic");
            }
        }
        Xtl_SetObjResult(i, list.get());
        return XTL_OK;
    } catch (const std::exception &e) {
        return fail(i, e.what());
    } catch (...) {
        return fail(i, "Shiba query failed");
    }
}

bool set_global(Xtl_Interp *i, const char *name, const char *text, int size = -1) {
    auto value = Xtl_NewStringObj(text ? text : "", size);
    if (!value) return false;
    const int code = Xtl_SetVar(i, name, value, XTL_GLOBAL_ONLY | XTL_LEAVE_ERR_MSG);
    Xtl_DecrRefCount(value);
    return code == XTL_OK;
}

void report(char *error, size_t n, const char *message) {
    if (error && n) std::snprintf(error, n, "%s", *message ? message : "Tcl execution failed");
}
} // namespace
int sh_tcl(const char *script, const sh_script_data *d, sh_write write, void *user, char *error,
           size_t n) {
    if (error && n) *error = '\0';
    if (!script || !d || !write || (!d->data && d->size)) {
        report(error, n, "invalid Tcl adapter arguments");
        return 0;
    }
    if (d->context && !sh_policy_allows(d->context, SH_ALLOW_SCRIPTS)) {
        if (error && n) std::snprintf(error, n, "%s", "scripts denied by trust policy");
        return 0;
    }
    if (d->size > std::numeric_limits<int>::max()) {
        report(error, n, "Tcl script data exceeds Xtl's maximum string size");
        return 0;
    }
    try {
        Bridge b{d, write, user};
        std::unique_ptr<Xtl_Interp, decltype(&Xtl_DeleteInterp)> interp(Xtl_CreateInterp(),
                                                                      Xtl_DeleteInterp);
        auto i = interp.get();
        if (!i) {
            report(error, n, "could not create Tcl interpreter");
            return 0;
        }
        // Keep Xtl's native command for explicit channels other than stdout.
        Tcl_CmdInfo puts, chan;
        if (!Tcl_GetCommandInfo(i, "puts", &puts) || !puts.isNativeObjectProc ||
            puts.deleteProc || !Tcl_GetCommandInfo(i, "chan", &chan) ||
            !chan.isNativeObjectProc || chan.deleteProc ||
            Xtl_CreateObjCommand(i, "puts", output, &b, nullptr) != XTL_OK) {
            report(error, n, "could not install Tcl output command");
            return 0;
        }
        b.channel_puts = puts.objProc;
        b.channel_data = puts.objClientData;
        b.channel_command = chan.objProc;
        b.channel_command_data = chan.objClientData;
        if (Xtl_CreateObjCommand(i, "chan", channel, &b, nullptr) != XTL_OK) {
            report(error, n, "could not install Tcl channel command");
            return 0;
        }
        if (Xtl_CreateObjCommand(i, "shiba_kind", lookup<false>, &b, nullptr) != XTL_OK ||
            Xtl_CreateObjCommand(i, "shiba_text", lookup<true>, &b, nullptr) != XTL_OK ||
            Xtl_CreateObjCommand(i, "shiba_semantic_status", query<Query::status>, &b, nullptr) != XTL_OK ||
            Xtl_CreateObjCommand(i, "shiba_semantic_revision", query<Query::revision>, &b, nullptr) != XTL_OK ||
            Xtl_CreateObjCommand(i, "shiba_semantic_declaration", query<Query::declaration>, &b, nullptr) != XTL_OK ||
            Xtl_CreateObjCommand(i, "shiba_semantic_type", query<Query::type>, &b, nullptr) != XTL_OK ||
            Xtl_CreateObjCommand(i, "shiba_semantic_visible", query<Query::visible>, &b, nullptr) != XTL_OK ||
            Xtl_CreateObjCommand(i, "shiba_diag_count", query<Query::diag_count>, &b, nullptr) != XTL_OK ||
            Xtl_CreateObjCommand(i, "shiba_diag", query<Query::diag>, &b, nullptr) != XTL_OK ||
            !set_global(i, "shiba_count", std::to_string(sh_count(d->context, SH_AST)).c_str()) ||
            !set_global(i, "shiba_line", std::to_string(d->line).c_str()) ||
            !set_global(i, "shiba_data", d->data, static_cast<int>(d->size)) ||
            !set_global(i, "shiba_source", d->source) || !set_global(i, "shiba_file", d->file) ||
            !set_global(i, "shiba_argument", d->argument)) {
            const char *message = Xtl_GetStringResult(i);
            report(error, n, *message ? message : "could not initialize Tcl script bindings");
            return 0;
        }
        const int code = Tcl_Eval(i, script);
        if (b.failed) {
            report(error, n, writer_error);
        } else if (code == TCL_OK) {
            return 1;
        } else if (error && n) {
            const char *message = Xtl_GetStringResult(i);
            const auto line = Xtl_GetErrorLine(i);
            const char *file = d->file && *d->file ? d->file : "Tcl script";
            if (line > 0) {
                std::snprintf(error, n, "%s:%d: %s", file, line,
                              *message ? message : "Tcl execution failed");
            } else {
                report(error, n, message);
            }
        }
    } catch (const std::exception &e) {
        report(error, n, e.what());
    } catch (...) {
        report(error, n, "Tcl execution failed");
    }
    return 0;
}
