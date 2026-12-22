#include "bytecode.h"
#include "trace_jit.h"
#include "../il/pipeline.h"

#include <stdlib.h>
#include <string.h>

#include "../compiler/expr.h"
#include "../runtime/xtlmt_heap.h"
#include "../runtime/internal.h"

static int temp_ok(const Xtl_ILUnit *unit, int temp, Xtl_Obj **tmps) {
    if (temp < 0 || temp >= unit->numTmps || !tmps[temp]) return 0;
    return 1;
}

static int vm_error(Xtl_Interp *ip, const Xtl_ILInsn *insn,
                    const char *message) {
    if (insn && insn->line > 0) ip->errorLine = insn->line;
    Xtl_SetError(ip, "%s", message);
    return XTL_ERROR;
}

static void set_temp(Xtl_Obj **tmps, int temp, Xtl_Obj *value) {
    Xtl_DecrRefCount(tmps[temp]);
    tmps[temp] = value;
}

static int replay_expression(Xtl_Interp *ip, const char *source) {
    Xtl_ParseCursor cursor = {.next = source, .end = source + strlen(source),
                               .loc = {.line = 1, .column = 1}};
    Xtl_Command command;
    int parsed = Xtl_ParseNext(&cursor, &command);
    if (parsed < 0) return Xtl_SetError(ip, "%s", cursor.error);
    if (parsed == 0) return XTL_OK;
    int status = Xtl_EvalOneCommand(ip, &command);
    Xtl_CommandFree(&command);
    return status;
}

int Xtl_VMExecute(Xtl_Interp *ip, const Xtl_ILUnit *unit) {
    Xtl_Obj **tmps = NULL;
    int last = -1;
    int rc = XTL_OK;
    int directExpr;
    if (!ip || !unit) return XTL_ERROR;
    if (!Xtl_ILCallGuardsMatch(ip, unit))
        return Xtl_SetError(ip, "IL guard failed: command redefined; recompile");
    if (ip->guardEpoch != unit->guardEpoch || ip->varEpoch != unit->varEpoch)
        return Xtl_SetError(ip, "IL guard failed: epoch moved; recompile");

    /* A source unit that does not begin with CALL is either empty or the
     * compiler's single-command expr specialization. A proc can execute in
     * a namespace different from the one where its unit was compiled. */
    directExpr = unit->source && unit->count > 1 && unit->insns[0].op != XTL_IL_CALL;
    if (directExpr && (ip->profileOn || !Xtl_IsBuiltinExpr(ip)))
        return replay_expression(ip, unit->source);
    if (directExpr) ip->cmdCount++;
    if (unit->numTmps > 0) {
        tmps = (Xtl_Obj **)dt_calloc((size_t)unit->numTmps,
                                        sizeof(Xtl_Obj *));
        if (!tmps) {
            return Xtl_SetError(ip, "out of memory");
        }
    }
    for (size_t pc = 0; pc < unit->count && rc == XTL_OK && !ip->deleted;) {
        size_t resume = Xtl_TraceDispatch(unit, pc, tmps, &last, &ip->errorLine);
        if (resume != pc) {
            pc = resume;
            continue;
        }
        const Xtl_ILInsn *insn = &unit->insns[pc];
        size_t next = pc + 1;
        switch (insn->op) {
            case XTL_IL_CONST: {
                Xtl_Obj *o = Xtl_NewStringObj(
                    insn->text ? insn->text : "", -1);
                if (!o) {
                    rc = vm_error(ip, insn, "out of memory");
                    break;
                }
                set_temp(tmps, insn->dst, o);
                last = insn->dst;
                break;
            }
            case XTL_IL_LOADVAR: {
                if (insn->line > 0) ip->errorLine = insn->line;
                Xtl_Obj *borrowed = Xtl_GetVar2Ex(ip, insn->text, NULL, XTL_LEAVE_ERR_MSG);
                if (!borrowed) {
                    Xtl_SetResultStr(ip, ip->errorMsg);
                    rc = XTL_ERROR;
                    break;
                }
                Xtl_IncrRefCount(borrowed);
                set_temp(tmps, insn->dst, borrowed);
                last = insn->dst;
                break;
            }
            case XTL_IL_STOREVAR: {
                if (!temp_ok(unit, insn->src1, tmps)) {
                    rc = vm_error(ip, insn, "undefined temp");
                    break;
                }
                if (Xtl_SetVar2Ex(ip, insn->text, NULL,
                                  tmps[insn->src1], XTL_LEAVE_ERR_MSG) != XTL_OK) {
                    if (insn->line > 0) ip->errorLine = insn->line;
                    Xtl_SetResultStr(ip, ip->errorMsg);
                    rc = XTL_ERROR;
                    break;
                }
                last = insn->src1;
                break;
            }
            case XTL_IL_ADD:
            case XTL_IL_SUB:
            case XTL_IL_MUL:
            case XTL_IL_DIV:
            case XTL_IL_MOD:
            case XTL_IL_AND:
            case XTL_IL_OR:
            case XTL_IL_XOR: {
                if (!temp_ok(unit, insn->src1, tmps) ||
                    !temp_ok(unit, insn->src2, tmps)) {
                    rc = vm_error(ip, insn, "undefined temp");
                    break;
                }
                if (insn->line > 0) ip->errorLine = insn->line;
                Xtl_Obj *result = NULL;
                char op = Xtl_ILArithmeticChar(insn->op);
                rc = Xtl_EvalArithmetic(ip, op, tmps[insn->src1], tmps[insn->src2],
                                        &result);
                if (rc == XTL_OK) {
                    set_temp(tmps, insn->dst, result);
                    last = insn->dst;
                }
                break;
            }
            case XTL_IL_CALL: {
                int call_rc;
                Xtl_Obj *result;
                if (!insn->callCmd) {
                    rc = vm_error(ip, insn, "call without command");
                    break;
                }
                call_rc = Xtl_EvalOneCommand(ip, insn->callCmd);
                if (call_rc != XTL_OK) {
                    rc = call_rc;
                    break;
                }
                result = Xtl_GetObjResult(ip);
                if (result) Xtl_IncrRefCount(result);
                else result = Xtl_NewStringObj("", 0);
                if (!result) {
                    rc = vm_error(ip, insn, "out of memory");
                    break;
                }
                set_temp(tmps, insn->dst, result);
                last = insn->dst;
                break;
            }
            case XTL_IL_RETURN: {
                if (!temp_ok(unit, insn->src1, tmps)) {
                    rc = vm_error(ip, insn, "undefined temp");
                    break;
                }
                Xtl_SetObjResult(ip, tmps[insn->src1]);
                rc = XTL_RETURN;
                break;
            }
            case XTL_IL_JUMP:
                next = insn->target;
                break;
            case XTL_IL_JUMP_IF_FALSE: {
                int truth;
                if (!temp_ok(unit, insn->src1, tmps)) {
                    rc = vm_error(ip, insn, "undefined temp");
                    break;
                }
                if (insn->line > 0) ip->errorLine = insn->line;
                rc = Xtl_ExprIntegerTruth(ip, tmps[insn->src1], &truth);
                if (rc == XTL_OK) {
                    if (!truth) next = insn->target;
                    Xtl_TraceObserveBranch(unit, pc, next);
                }
                break;
            }
            case XTL_IL_DONE:
                goto complete;
            default:
                rc = vm_error(ip, insn, "bad opcode");
                break;
        }
        pc = next;
    }
complete:
    if (rc == XTL_OK) {
        int result = unit->resultTemp >= 0 ? unit->resultTemp : last;
        if (temp_ok(unit, result, tmps)) Xtl_SetObjResult(ip, tmps[result]);
    }
    if (directExpr && Tcl_AsyncReady()) rc = Tcl_AsyncInvoke(ip, rc);
    if (rc == XTL_ERROR && directExpr) {
        Xtl_LogError(ip, unit->source, strlen(unit->source), unit->insns[0].line);
    }
    if (tmps) {
        int t;
        for (t = 0; t < unit->numTmps; t++) Xtl_DecrRefCount(tmps[t]);
        dt_free(tmps);
    }
    return rc;
}
