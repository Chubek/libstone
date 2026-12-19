#include "shiba30.h"
#include <xtl.h>
#include <cstdio>
#include <cstring>
#include <memory>

namespace {
struct Bridge {
    const sh_script_data *data;
    sh_write write;
    void *user;
};
int output(void *ctx, Xtl_Interp *, int argc, Xtl_Obj *const *argv) {
    auto &b = *static_cast<Bridge *>(ctx);
    if (argc != 2 && !(argc == 3 && !std::strcmp(Xtl_GetString(argv[1]), "-nonewline")))
        return XTL_ERROR;
    int len = 0;
    auto s = Xtl_GetStringFromObj(argv[argc - 1], &len);
    return s && len >= 0 && b.write(b.user, s, len) && (argc == 3 || b.write(b.user, "\n", 1))
               ? XTL_OK
               : XTL_ERROR;
}
int lookup(void *ctx, Xtl_Interp *i, int argc, Xtl_Obj *const *argv) {
    auto &b = *static_cast<Bridge *>(ctx);
    long id;
    sh_node node;
    if (argc != 2 || Xtl_GetIntFromObj(i, argv[1], &id) != XTL_OK || id < 0 || id >= SH_NONE ||
        !sh_get(b.data->context, SH_AST, id, &node))
        return XTL_ERROR;
    bool text = std::strcmp(Xtl_GetString(argv[0]), "shiba_text") == 0;
    Xtl_SetObjResult(i, Xtl_NewStringObj(text ? node.text : node.kind, -1));
    return XTL_OK;
}
} // namespace
int sh_tcl(const char *script, const sh_script_data *d, sh_write write, void *user, char *error,
           size_t n) {
    if (!script || !d || !write) return 0;
    try {
        Bridge b{d, write, user};
        std::unique_ptr<Xtl_Interp, decltype(&Xtl_DeleteInterp)> interp(Xtl_CreateInterp(),
                                                                        Xtl_DeleteInterp);
        auto i = interp.get();
        if (!i) return 0;
        Xtl_DeleteCommand(i, "puts");
        Xtl_CreateObjCommand(i, "puts", output, &b, nullptr);
        Xtl_CreateObjCommand(i, "shiba_kind", lookup, &b, nullptr);
        Xtl_CreateObjCommand(i, "shiba_text", lookup, &b, nullptr);
        Xtl_SetVar(i, "shiba_count", Xtl_NewIntObj(sh_count(d->context, SH_AST)), XTL_GLOBAL_ONLY);
        Xtl_SetVar(i, "shiba_line", Xtl_NewIntObj(d->line), XTL_GLOBAL_ONLY);
        Xtl_SetVar(i, "shiba_data",
                   Xtl_NewStringObj(d->data ? d->data : "", d->data ? int(d->size) : 0),
                   XTL_GLOBAL_ONLY);
        Xtl_SetVar(i, "shiba_source", Xtl_NewStringObj(d->source ? d->source : "", -1),
                   XTL_GLOBAL_ONLY);
        Xtl_SetVar(i, "shiba_file", Xtl_NewStringObj(d->file ? d->file : "", -1), XTL_GLOBAL_ONLY);
        Xtl_SetVar(i, "shiba_argument", Xtl_NewStringObj(d->argument ? d->argument : "", -1),
                   XTL_GLOBAL_ONLY);
        if (Xtl_Eval(i, script) == XTL_OK) return 1;
        if (error && n) std::snprintf(error, n, "%s", Xtl_GetStringResult(i));
    } catch (...) {
        if (error && n) std::snprintf(error, n, "Tcl execution failed");
    }
    return 0;
}
