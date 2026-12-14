#include "xtl.h"

#include <stdio.h>
#include <string.h>

#include "../il/il.h"
#include "../runtime/xtlmt_heap.h"
#include "../runtime/scope.h"
#include "../vm/bytecode.h"

/* il_api.c - the public IL surface: units, guards, and equivalence.
 *
 * CompileScript/CompileProc run parse → lower → optimize and verify an
 * owned unit. ExecUnit verifies again (defense in depth: hand-built units
 * also pass through here) and runs the VM. EvalIL is the one-shot path.
 * Every failure is a controlled completion code with errorInfo set by the
 * shared dispatch — never a placeholder success.
 */

static Xtl_ILUnit *compile_body(Xtl_Interp *ip, const char *script,
                                char *errbuf, size_t errn) {
    Xtl_Script sc;
    char *parse_err = NULL;
    Xtl_ILUnit *unit;
    Xtl_ScriptInit(&sc);
    if (Xtl_ParseScript(script, strlen(script), &sc, &parse_err) != 0) {
        if (errbuf && errn) {
            snprintf(errbuf, errn, "%s", parse_err ? parse_err : "parse error");
        }
        Xtl_FreeParseError(parse_err);
        Xtl_ScriptFree(&sc);
        return NULL;
    }
    unit = Xtl_LowerScript(ip, &sc, script, errbuf, errn);
    Xtl_ScriptFree(&sc);
    if (unit && Xtl_ILOptimize(unit, errbuf, errn) != 0) {
        Xtl_FreeUnit(unit);
        return NULL;
    }
    return unit;
}

Xtl_ILUnit *Xtl_CompileScript(Xtl_Interp *ip, const char *script,
                              char *errbuf, int errn) {
    if (!ip || !script) {
        if (errbuf && errn > 0) snprintf(errbuf, (size_t)errn, "NULL input");
        return NULL;
    }
    return compile_body(ip, script, errbuf, errn > 0 ? (size_t)errn : 0);
}

Xtl_ILUnit *Xtl_CompileProc(Xtl_Interp *ip, const char *procName,
                                  char *errbuf, int errn) {
    struct ProcDef *pd;
    if (!ip || !procName) {
        if (errbuf && errn > 0) snprintf(errbuf, (size_t)errn, "NULL input");
        return NULL;
    }
    pd = Xtl_FindProc(ip, procName);
    if (!pd) {
        if (errbuf && errn > 0) {
            snprintf(errbuf, (size_t)errn, "no such proc \"%s\"", procName);
        }
        return NULL;
    }
    CommandEntry *entry = NULL;
    Xtl_CommandLookup(ip, procName, &entry);
    Namespace *saved = ip->curNs;
    ip->curNs = entry->ns;
    Xtl_ILUnit *unit = compile_body(ip, pd->body, errbuf, errn > 0 ? (size_t)errn : 0);
    ip->curNs = saved;
    return unit;
}

int Xtl_UnitIsStale(Xtl_Interp *ip, const Xtl_ILUnit *unit) {
    if (!ip || !unit) return 1;
    if (ip->guardEpoch != unit->guardEpoch) return 1;
    if (ip->varEpoch != unit->varEpoch) return 1;
    return !Xtl_ILCallGuardsMatch(ip, unit);
}

int Xtl_ExecUnit(Xtl_Interp *ip, Xtl_ILUnit *unit) {
    char message[256];
    if (!ip || !unit) return XTL_ERROR;
    if (Xtl_ILVerify(unit, message, sizeof(message)) != 0) {
        Xtl_SetError(ip, "invalid IL unit: %s", message);
        return XTL_ERROR;
    }
    if (Xtl_UnitIsStale(ip, unit)) {
        Xtl_SetError(ip, "stale IL unit: guard drift; recompile");
        return XTL_ERROR;
    }
    if (Xtl_EvalBegin(ip) != XTL_OK) return XTL_ERROR;
    return Xtl_EvalEnd(ip, Xtl_VMExecute(ip, unit));
}

static int execute_proc_body(Xtl_Interp *ip, void *unit) {
    return Xtl_ExecUnit(ip, unit);
}

int Xtl_ExecProcUnit(Xtl_Interp *ip, Xtl_ILUnit *unit,
                        const char *procName, int objc,
                        Xtl_Obj *const *objv) {
    if (!ip || !unit || !procName) return XTL_ERROR;
    if (objc < 1 || !objv || !objv[0])
        return Xtl_SetError(ip, "missing procedure command word");
    ProcDef *pd = Xtl_FindProc(ip, procName);
    if (!pd) return Xtl_SetError(ip, "no such proc \"%s\"", procName);
    if (!unit->source || strcmp(unit->source, pd->body) != 0)
        return Xtl_SetError(ip, "compiled unit does not match procedure body");
    CommandEntry *entry = NULL;
    Xtl_CommandLookup(ip, procName, &entry);
    pd->ns = entry->ns;
    Tcl_Preserve(ip);
    ++pd->refCount;
    int rc = Xtl_EvalProcBody(ip, pd, objc, objv, execute_proc_body, unit);
    Xtl_ReleaseProc(pd);
    Tcl_Release(ip);
    return rc;
}

int Xtl_EvalIL(Xtl_Interp *ip, const char *script) {
    if (!ip || !script) return XTL_ERROR;
    Xtl_ILUnit *unit = Xtl_CompileScript(ip, script, NULL, 0);
    /* Tcl evaluates complete commands before diagnosing a malformed suffix. */
    if (!unit) return Xtl_Eval(ip, script);
    int rc = Xtl_ExecUnit(ip, unit);
    Xtl_FreeUnit(unit);
    return rc;
}

int Xtl_DumpUnit(const Xtl_ILUnit *unit, char *buf, int bufsz) {
    if (!unit) return 0;
    return Xtl_ILPrint(unit, buf, bufsz > 0 ? (size_t)bufsz : 0);
}

void Xtl_FreeUnit(Xtl_ILUnit *unit) {
    if (!unit) return;
    Xtl_ILUnitFree(unit);
    dt_free(unit);
}
