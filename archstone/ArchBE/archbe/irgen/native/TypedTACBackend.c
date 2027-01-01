#include "TypedTACBackend.h"

#include <stdio.h>
#include <stdlib.h>

/* Bound the legacy verifier before any of its table walks. Besides linear
 * table checks, it searches for string terminators and checks phi predecessor
 * sets with nested loops. Bound those costs independently of declared capacity. */
enum {
    TAC_MAX_BLOCKS = 256,
    TAC_MAX_VALUES = 4096,
    TAC_MAX_PARAMS = 64,
    TAC_MAX_OPERATIONS = TAC_MAX_VALUES + TAC_MAX_BLOCKS,
    TAC_MAX_INPUTS = 16384
};
#define TAC_MAX_STRING_BYTES ((size_t)64 * 1024)
#define TAC_MAX_VERIFY_WORK ((size_t)64 * 1024 * 1024)

typedef struct {
    ArchMLMIRBlock *blocks;
    ArchMLMIRInst *insts;
    ArchMLMIRType *types;
    ArchMLValue *values, *params, *args;
} TACMIR;

static ArchMLBackendStatus tac_error(ArchMLBackendDiagnostic *diagnostic,
    ArchMLBackendStatus status, ArchMLBackendStage stage,
    size_t block, size_t operation, const char *message)
{
    if (diagnostic) {
        *diagnostic = (ArchMLBackendDiagnostic){
            .status = status, .stage = stage,
            .function = stage == ARCHML_BACKEND_VERIFY ? 0 : SIZE_MAX,
            .block = block, .instruction = operation
        };
        (void)snprintf(diagnostic->message, sizeof diagnostic->message, "%s", message);
    }
    return status;
}

static int tac_cancelled(const ArchMLBackendOptions *options)
{
    return options && options->cancelled && options->cancelled(options->user);
}

static ArchMLBackendStatus tac_preflight(const IR_Program *program,
    ArchMLBackendDiagnostic *diagnostic)
{
    size_t i, names, work = TAC_MAX_VERIFY_WORK;
    if (program->block_count > TAC_MAX_BLOCKS ||
        program->temporary_count > TAC_MAX_VALUES ||
        program->operation_count > TAC_MAX_OPERATIONS ||
        program->input_count > TAC_MAX_INPUTS ||
        program->string_size > TAC_MAX_STRING_BYTES)
        return tac_error(diagnostic, ARCHML_BACKEND_LIMIT, ARCHML_BACKEND_VERIFY,
            SIZE_MAX, SIZE_MAX, "typed TAC table limit");
    if (program->failed || !program->block_count ||
        program->block_count > program->block_capacity || !program->blocks ||
        program->temporary_count > program->temporary_capacity ||
        (program->temporary_count && !program->temporaries) ||
        program->operation_count > program->operation_capacity ||
        (program->operation_count && !program->operations) ||
        program->input_count > program->input_capacity ||
        (program->input_count && !program->inputs) ||
        program->string_size > program->string_capacity ||
        (program->string_size && !program->strings))
        return tac_error(diagnostic, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_VERIFY,
            SIZE_MAX, SIZE_MAX, "invalid typed TAC program or table storage");

    names = program->block_count + program->temporary_count + program->operation_count;
    work -= names + program->input_count;
    if (program->string_size && names > work / program->string_size)
        return tac_error(diagnostic, ARCHML_BACKEND_LIMIT, ARCHML_BACKEND_VERIFY,
            SIZE_MAX, SIZE_MAX, "typed TAC verification work limit (strings)");
    work -= names * program->string_size;

    for (i = 0; i < program->operation_count; ++i) {
        const IR_Operation *op = &program->operations[i];
        size_t n = op->input_count, cost;
        if (op->kind != IR_OP_PHI)
            continue;
        if (n > program->block_count)
            return tac_error(diagnostic, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_VERIFY,
                SIZE_MAX, i, "too many inputs for a typed TAC phi");
        /* Duplicate checking, followed by a scan of all potential predecessors
         * and an incoming-list lookup for each actual predecessor. */
        cost = n * n + program->block_count * (n + 1);
        if (cost > work)
            return tac_error(diagnostic, ARCHML_BACKEND_LIMIT, ARCHML_BACKEND_VERIFY,
                SIZE_MAX, i, "typed TAC verification work limit (phi predecessors)");
        work -= cost;
    }
    return ARCHML_BACKEND_OK;
}

static int tac_word(IR_Type type)
{
    return type.width == 64 &&
        (type.kind == IR_TYPE_BITS || type.kind == IR_TYPE_SINT || type.kind == IR_TYPE_UINT);
}

/* Only admit operations whose word semantics agree with MIR on all input
 * bit patterns. For example, MIR masks shift counts; TAC does not specify
 * what out-of-range counts do, so even word shifts are not admitted. */
static ArchMLMIROpcode tac_primitive(const IR_Program *program, const IR_Operation *op)
{
    switch (op->kind) {
    case IR_OP_CONSTANT: return ARCHML_MIR_CONST;
    case IR_OP_COPY: return ARCHML_MIR_COPY;
    case IR_OP_EQ: return ARCHML_MIR_EQ;
    case IR_OP_LT: {
        const IR_Input *left = &program->inputs[op->first_input];
        IR_Type type = program->temporaries[left->temp].type;
        if (tac_word(type)) {
            if (type.kind == IR_TYPE_SINT)
                return ARCHML_MIR_SLT;
            if (type.kind == IR_TYPE_UINT)
                return ARCHML_MIR_ULT;
        }
        return 0;
    }
    default: break;
    }
    if (!tac_word(op->type))
        return 0;
    switch (op->kind) {
    case IR_OP_ADD: return ARCHML_MIR_ADD;
    case IR_OP_SUB: return ARCHML_MIR_SUB;
    case IR_OP_MUL: return ARCHML_MIR_MUL;
    case IR_OP_AND: return ARCHML_MIR_AND;
    case IR_OP_OR: return ARCHML_MIR_OR;
    case IR_OP_XOR: return ARCHML_MIR_XOR;
    default: return 0;
    }
}

static ArchMLBackendStatus tac_build(const IR_Program *program,
    const ArchMLBackendOptions *options, TACMIR *mir, ArchMLMIRFunction *function,
    ArchMLBackendDiagnostic *diagnostic)
{
    size_t b, k, value = 0, param = 0, inst = 0;
    IR_Type result = { .kind = IR_TYPE_VOID };
    int has_return = 0;

    for (b = 0; b < program->block_count; ++b) {
        const IR_BasicBlock *bb = &program->blocks[b];
        ArchMLMIRBlock *block = &mir->blocks[b];
        if (tac_cancelled(options))
            return tac_error(diagnostic, ARCHML_BACKEND_CANCELLED, ARCHML_BACKEND_VERIFY,
                b, SIZE_MAX, "native compilation cancelled");
        block->params = mir->params + param;
        block->insts = mir->insts + inst;
        for (k = 0; k < bb->operation_count; ++k) {
            size_t index = bb->first_operation + k;
            const IR_Operation *op = &program->operations[index];

            if (op->effect_in != IR_TEMP_NONE || op->effect_out != IR_TEMP_NONE ||
                op->kind == IR_OP_EFFECT_START || op->kind == IR_OP_CALL ||
                op->kind == IR_OP_LOAD || op->kind == IR_OP_STORE ||
                op->type.kind == IR_TYPE_EFFECT)
                return tac_error(diagnostic, ARCHML_BACKEND_UNSUPPORTED, ARCHML_BACKEND_VERIFY,
                    b, index, "typed TAC native adapter does not support effects, calls or memory");
            if (op->kind != IR_OP_CONSTANT && op->immediate)
                return tac_error(diagnostic, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_VERIFY,
                    b, index, "unexpected typed TAC immediate");
            if (op->result != IR_TEMP_NONE) {
                if (!tac_word(op->type) && op->type.kind != IR_TYPE_BOOL)
                    return tac_error(diagnostic, ARCHML_BACKEND_UNSUPPORTED, ARCHML_BACKEND_VERIFY,
                        b, index, "typed TAC native adapter requires a 64-bit scalar or internal bool");
                mir->values[op->result] = (ArchMLValue)value;
                mir->types[value++] = ARCHML_MIR_I64;
            }

            switch (op->kind) {
            case IR_OP_PARAMETER:
                if (b || k != function->param_count)
                    return tac_error(diagnostic, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_VERIFY,
                        b, index, "typed TAC parameters must precede entry instructions");
                if (!tac_word(op->type))
                    return tac_error(diagnostic, ARCHML_BACKEND_UNSUPPORTED, ARCHML_BACKEND_VERIFY,
                        b, index, "typed TAC ABI parameters must be 64-bit scalars");
                if (function->param_count == TAC_MAX_PARAMS)
                    return tac_error(diagnostic, ARCHML_BACKEND_LIMIT, ARCHML_BACKEND_VERIFY,
                        b, index, "typed TAC ABI parameter limit");
                ++function->param_count;
                break;
            case IR_OP_PHI:
                if (!b || k != block->param_count)
                    return tac_error(diagnostic, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_VERIFY,
                        b, index, "typed TAC phis must precede non-entry instructions");
                mir->params[param++] = mir->values[op->result];
                ++block->param_count;
                break;
            case IR_OP_BRANCH:
                block->term = (ArchMLMIRTerm){ .kind = ARCHML_MIR_BR,
                    .value = ARCHML_MIR_NONE, .yes.target = op->target_true };
                break;
            case IR_OP_COND_BRANCH:
                block->term = (ArchMLMIRTerm){ .kind = ARCHML_MIR_CBR,
                    .value = program->inputs[op->first_input].temp,
                    .yes.target = op->target_true, .no.target = op->target_false };
                break;
            case IR_OP_RETURN: {
                IR_Type type = { .kind = IR_TYPE_VOID };
                IR_Temp returned = IR_TEMP_NONE;
                if (op->input_count) {
                    returned = program->inputs[op->first_input].temp;
                    type = program->temporaries[returned].type;
                    if (!tac_word(type))
                        return tac_error(diagnostic, ARCHML_BACKEND_UNSUPPORTED, ARCHML_BACKEND_VERIFY,
                            b, index, "typed TAC ABI returns must be void or 64-bit scalars");
                }
                if (has_return && !ir_type_equal(result, type))
                    return tac_error(diagnostic, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_VERIFY,
                        b, index, "typed TAC return types differ");
                has_return = 1;
                result = type;
                block->term = (ArchMLMIRTerm){ .kind = ARCHML_MIR_RETURN,
                    .value = returned == IR_TEMP_NONE ? ARCHML_MIR_NONE : returned };
                break;
            }
            default: {
                ArchMLMIROpcode opcode = tac_primitive(program, op);
                if (!opcode)
                    return tac_error(diagnostic, ARCHML_BACKEND_UNSUPPORTED, ARCHML_BACKEND_VERIFY,
                        b, index, "typed TAC operation has no exact native primitive for its type");
                mir->insts[inst++] = (ArchMLMIRInst){
                    .op = opcode, .dst = mir->values[op->result], .imm = op->immediate,
                    /* Remap inputs after assigning all IDs. A dominating
                     * definition can be later in block layout order. */
                    .a = op->input_count ? program->inputs[op->first_input].temp
                                         : ARCHML_MIR_NONE,
                    .b = op->input_count == 2 ? program->inputs[op->first_input + 1].temp
                                              : ARCHML_MIR_NONE
                };
                ++block->inst_count;
                break;
            }
            }
        }
    }
    function->result = result.kind == IR_TYPE_VOID ? ARCHML_MIR_VOID : ARCHML_MIR_I64;
    return ARCHML_BACKEND_OK;
}

static int tac_edge(const IR_Program *program, TACMIR *mir, IR_Block predecessor,
    ArchMLMIREdge *edge, size_t *offset)
{
    const IR_BasicBlock *target = &program->blocks[edge->target];
    size_t k, count = mir->blocks[edge->target].param_count;
    if (!count)
        return 1;
    /* Each distinct edge argument consumes one verified TAC phi input. */
    if (count > program->input_count - *offset)
        return 0;
    edge->arg_count = count;
    edge->args = mir->args + *offset;
    for (k = 0; k < count; ++k) {
        const IR_Operation *phi = &program->operations[target->first_operation + k];
        const IR_Input *inputs = &program->inputs[phi->first_input];
        size_t j;
        for (j = 0; j < phi->input_count && inputs[j].predecessor != predecessor; ++j)
            ;
        if (j == phi->input_count)
            return 0; /* Structural verification already checked completeness. */
        mir->args[(*offset)++] = mir->values[inputs[j].temp];
    }
    return 1;
}

static ArchMLBackendStatus tac_connect(const IR_Program *program,
    const ArchMLBackendOptions *options, TACMIR *mir, ArchMLBackendDiagnostic *diagnostic)
{
    size_t b, offset = 0, inst = 0;
    for (b = 0; b < program->block_count; ++b) {
        ArchMLMIRBlock *block = &mir->blocks[b];
        ArchMLMIRTerm *term = &block->term;
        size_t j;
        if (tac_cancelled(options))
            return tac_error(diagnostic, ARCHML_BACKEND_CANCELLED, ARCHML_BACKEND_VERIFY,
                b, SIZE_MAX, "native compilation cancelled");
        for (j = 0; j < block->inst_count; ++j) {
            ArchMLMIRInst *op = &mir->insts[inst++];
            if (op->a != ARCHML_MIR_NONE)
                op->a = mir->values[op->a];
            if (op->b != ARCHML_MIR_NONE)
                op->b = mir->values[op->b];
        }
        if (term->value != ARCHML_MIR_NONE)
            term->value = mir->values[term->value];
        if (term->kind == ARCHML_MIR_RETURN)
            continue;
        if (!tac_edge(program, mir, (IR_Block)b, &term->yes, &offset))
            break;
        if (term->kind == ARCHML_MIR_CBR) {
            /* TAC keys phis by predecessor, not by conditional arm. */
            if (term->no.target == term->yes.target)
                term->no = term->yes;
            else if (!tac_edge(program, mir, (IR_Block)b, &term->no, &offset))
                break;
        }
    }
    if (b != program->block_count)
        return tac_error(diagnostic, ARCHML_BACKEND_INTERNAL, ARCHML_BACKEND_VERIFY,
            b, SIZE_MAX, "failed to map verified typed TAC edge arguments");
    return ARCHML_BACKEND_OK;
}

ArchMLBackendStatus archml_typed_tac_backend_compile_ex(
    const IR_Program *program, const char *symbol,
    const ArchMLBackendOptions *options, unsigned flags, ArchMLBackendArtifact *artifact,
    ArchMLBackendDiagnostic *diagnostic)
{
    IR_Diagnostic ir_diagnostic;
    TACMIR mir;
    ArchMLMIRFunction function = {0};
    ArchMLMIRModule module = { .version = ARCHML_MIR_SCHEMA_VERSION,
        .functions = &function, .function_count = 1 };
    ArchMLBackendStatus status;
    size_t values, args;

    if (!program || !symbol || !artifact || artifact->data || artifact->size)
        return tac_error(diagnostic, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_INPUT,
            SIZE_MAX, SIZE_MAX, "a typed TAC program, symbol, and empty artifact are required");
    if (tac_cancelled(options))
        return tac_error(diagnostic, ARCHML_BACKEND_CANCELLED, ARCHML_BACKEND_INPUT,
            SIZE_MAX, SIZE_MAX, "native compilation cancelled");
    status = tac_preflight(program, diagnostic);
    if (status != ARCHML_BACKEND_OK)
        return status;
    if (!ir_verify(program, &ir_diagnostic)) {
        size_t index = ir_diagnostic.operation, block = SIZE_MAX;
        if (index < program->operation_count &&
            program->operations[index].block < program->block_count)
            block = program->operations[index].block;
        return tac_error(diagnostic, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_VERIFY,
            block, index, ir_diagnostic.message);
    }
    if (tac_cancelled(options))
        return tac_error(diagnostic, ARCHML_BACKEND_CANCELLED, ARCHML_BACKEND_VERIFY,
            SIZE_MAX, SIZE_MAX, "native compilation cancelled");

    values = program->temporary_count ? program->temporary_count : 1;
    args = program->input_count ? program->input_count : 1;
    mir.blocks = calloc(program->block_count, sizeof *mir.blocks);
    mir.insts = malloc(values * sizeof *mir.insts);
    mir.types = malloc(values * sizeof *mir.types);
    mir.values = malloc(values * sizeof *mir.values);
    mir.params = malloc(values * sizeof *mir.params);
    mir.args = malloc(args * sizeof *mir.args);
    if (!mir.blocks || !mir.insts || !mir.types || !mir.values || !mir.params || !mir.args) {
        status = tac_error(diagnostic, ARCHML_BACKEND_NOMEM, ARCHML_BACKEND_INPUT,
            SIZE_MAX, SIZE_MAX, "cannot allocate typed TAC adapter MachineIR tables");
        goto done;
    }
    function.name = symbol;
    function.blocks = mir.blocks;
    function.block_count = program->block_count;
    function.types = mir.types;
    function.value_count = program->temporary_count;
    status = tac_build(program, options, &mir, &function, diagnostic);
    if (status == ARCHML_BACKEND_OK)
        status = tac_connect(program, options, &mir, diagnostic);
    if (status == ARCHML_BACKEND_OK)
        status = archml_backend_compile_ex(&module, options, flags, artifact, diagnostic);

done:
    free(mir.args);
    free(mir.params);
    free(mir.values);
    free(mir.types);
    free(mir.insts);
    free(mir.blocks);
    return status;
}

ArchMLBackendStatus archml_typed_tac_backend_compile(
    const IR_Program *program, const char *symbol,
    const ArchMLBackendOptions *options, ArchMLBackendArtifact *artifact,
    ArchMLBackendDiagnostic *diagnostic)
{
    return archml_typed_tac_backend_compile_ex(program, symbol, options, 0, artifact, diagnostic);
}

/* Extended C scalar profile. Keep the legacy all-word entry point unchanged;
 * this is an additive adapter with a typed external-declaration contract. */
#include <string.h>

#define TAC_C_MAX_MIR_VALUES 4096u
#define TAC_C_MAX_INSTRUCTIONS (TAC_MAX_OPERATIONS * 8u)
#define TAC_C_MAX_IMPORTS 128u

typedef struct {
    const IR_Program *p;
    const ArchMLTACEnvironment *env;
    const ArchMLBackendOptions *options;
    ArchMLBackendDiagnostic *diag;
    ArchMLBackendStatus status;
    size_t block, operation;
    ArchMLMIRFunction f;
    ArchMLMIRBlock *blocks;
    ArchMLMIRInst *insts;
    ArchMLMIRType *types, *import_types;
    ArchMLMIRImport *imports;
    ArchMLValue *map, *params, *args;
    IR_Type self_params[TAC_MAX_PARAMS], result;
    size_t inst_count, param_count, arg_count;
    int rv64;
} TAC_C;

static int c_bad(TAC_C *c, ArchMLBackendStatus status, const char *why)
{
    if (c->status == ARCHML_BACKEND_OK)
        c->status = tac_error(c->diag, status, ARCHML_BACKEND_VERIFY,
            c->block, c->operation, why);
    return 0;
}

static int c_int(IR_Type t)
{
    return !t.domain && ((t.kind == IR_TYPE_BOOL && t.width == 1) ||
        ((t.kind == IR_TYPE_BITS || t.kind == IR_TYPE_UINT || t.kind == IR_TYPE_SINT) &&
         t.width > 0 && t.width <= 64));
}

static ArchMLMIRType c_type(IR_Type t)
{
    if (t.domain) return ARCHML_MIR_VOID;
    if (c_int(t)) return ARCHML_MIR_I64;
    if (t.kind == IR_TYPE_ADDRESS && t.width == 64) return ARCHML_MIR_PTR;
    if (t.kind == IR_TYPE_FLOAT && t.width == 32) return ARCHML_MIR_F32;
    if (t.kind == IR_TYPE_FLOAT && t.width == 64) return ARCHML_MIR_F64;
    return ARCHML_MIR_VOID;
}

static int c_abi(IR_Type t)
{
    if (!c_int(t)) return c_type(t) != ARCHML_MIR_VOID;
    return t.kind == IR_TYPE_BOOL || t.width == 8 || t.width == 16 ||
        t.width == 32 || t.width == 64;
}

static int c_result_abi(IR_Type t)
{
    return (t.kind == IR_TYPE_VOID && !t.width && !t.domain) || c_abi(t);
}

static ArchMLValue c_value(TAC_C *c, ArchMLMIRType t)
{
    if (c->status || c->f.value_count >= TAC_C_MAX_MIR_VALUES || !t) {
        c_bad(c, !t ? ARCHML_BACKEND_INVALID : ARCHML_BACKEND_LIMIT,
              "C scalar native adapter value capacity/type");
        return ARCHML_MIR_NONE;
    }
    c->types[c->f.value_count] = t;
    return (ArchMLValue)c->f.value_count++;
}

static int c_emit(TAC_C *c, ArchMLMIROpcode op, ArchMLValue d,
    ArchMLValue a, ArchMLValue b, uint64_t imm)
{
    if (c->status) return 0;
    if (c->inst_count >= TAC_C_MAX_INSTRUCTIONS)
        return c_bad(c, ARCHML_BACKEND_LIMIT, "C scalar native instruction capacity");
    c->insts[c->inst_count++] = (ArchMLMIRInst){ .op = op, .dst = d,
        .a = a, .b = b, .imm = imm };
    ++c->blocks[c->block].inst_count;
    return 1;
}

static ArchMLValue c_tmp(TAC_C *c, ArchMLMIRType t, ArchMLMIROpcode op,
    ArchMLValue a, ArchMLValue b, uint64_t imm)
{
    ArchMLValue d = c_value(c, t);
    (void)c_emit(c, op, d, a, b, imm);
    return d;
}

static ArchMLValue c_input(TAC_C *c, const IR_Operation *op, size_t i)
{
    return c->map[c->p->inputs[op->first_input + i].temp];
}

static IR_Type c_input_type(TAC_C *c, const IR_Operation *op, size_t i)
{
    return c->p->temporaries[c->p->inputs[op->first_input + i].temp].type;
}

static int c_copy(TAC_C *c, ArchMLValue d, ArchMLValue a)
{
    return c_emit(c, ARCHML_MIR_COPY, d, a, ARCHML_MIR_NONE, 0);
}

static int c_norm(TAC_C *c, ArchMLValue d, ArchMLValue a, IR_Type t)
{
    if (c_int(t) && t.width < 64)
        return c_emit(c, ARCHML_MIR_TRUNC, d, a, ARCHML_MIR_NONE, t.width);
    return c_copy(c, d, a);
}

static ArchMLValue c_signed(TAC_C *c, ArchMLValue a, IR_Type t)
{
    return t.width < 64 ? c_tmp(c, ARCHML_MIR_I64, ARCHML_MIR_SEXT,
        a, ARCHML_MIR_NONE, t.width) : a;
}

static ArchMLValue c_integer_extend(TAC_C *c, ArchMLValue a, IR_Type t)
{
    return t.kind == IR_TYPE_SINT ? c_signed(c, a, t) : a;
}

/* All internal narrow values are zero-normalized. RV64 LP64 requires
 * integral scalars narrower than XLEN, including uint32_t, to be widened
 * to 32 bits according to signedness and then sign-extended to XLEN.
 * SysV/AAPCS64 callers observe only the narrow result bits. */
static ArchMLValue c_outgoing(TAC_C *c, ArchMLValue a, IR_Type t)
{
    if (!c_int(t)) return a;
    if (c->rv64 && t.width == 32) return c_signed(c, a, t);
    return c_integer_extend(c, a, t);
}

static int c_result(TAC_C *c, const IR_Operation *op, ArchMLMIROpcode code,
    ArchMLValue a, ArchMLValue b, uint64_t imm)
{
    ArchMLValue d = c->map[op->result];
    if (c_int(op->type) && op->type.width < 64) {
        ArchMLValue raw = c_tmp(c, ARCHML_MIR_I64, code, a, b, imm);
        return c_norm(c, d, raw, op->type);
    }
    return c_emit(c, code, d, a, b, imm);
}

static ArchMLValue c_zero(TAC_C *c, ArchMLMIRType type)
{
    return c_tmp(c, type, type == ARCHML_MIR_I64 ? ARCHML_MIR_CONST : ARCHML_MIR_FCONST,
                 ARCHML_MIR_NONE, ARCHML_MIR_NONE, 0);
}

/* An LP64 soft-float provider transports IEEE bit patterns but has no
 * arithmetic hardware. A C frontend may explicitly declare standard
 * compiler-runtime helpers. Match their exact scalar declarations before
 * emitting ordinary verified MIR calls; never implicitly link a runtime.
 * These helpers are required to implement the corresponding FP operation
 * without other observable effects (this profile does not model fenv). */
static int c_soft_call(TAC_C *c, const char *name, IR_Type result,
    ArchMLValue d, const IR_Type *types, const ArchMLValue *values, size_t n)
{
    const ArchMLTACImport *imp = NULL;
    size_t i;
    ArchMLValue *args = c->args + c->arg_count;
    for (i = 0; i < c->env->import_count; ++i)
        if (!strcmp(c->env->imports[i].name, name)) { imp = &c->env->imports[i]; break; }
    if (!imp) {
        char message[192];
        (void)snprintf(message,sizeof message,
                       "RV64 soft-float operation requires an explicitly declared runtime helper %s",name);
        return c_bad(c, ARCHML_BACKEND_UNSUPPORTED,message);
    }
    if (!ir_type_equal(imp->result, result) || imp->param_count != n)
        return c_bad(c, ARCHML_BACKEND_INVALID, "RV64 soft-float runtime helper signature mismatch");
    if (n > c->p->input_count - c->arg_count)
        return c_bad(c, ARCHML_BACKEND_INTERNAL, "C scalar runtime argument arena exhausted");
    for (i = 0; i < n; ++i) {
        if (!ir_type_equal(types[i], imp->params[i]))
            return c_bad(c, ARCHML_BACKEND_INVALID, "RV64 soft-float runtime helper argument type mismatch");
        args[i] = values[i];
    }
    c->arg_count += n;
    if (!c_emit(c, ARCHML_MIR_CALL, d, ARCHML_MIR_NONE, ARCHML_MIR_NONE, 0)) return 0;
    c->insts[c->inst_count-1].symbol = name;
    c->insts[c->inst_count-1].args = args;
    c->insts[c->inst_count-1].arg_count = n;
    return 1;
}

static int c_soft_convert(TAC_C *c, const IR_Operation *op, ArchMLValue a, IR_Type from)
{
    IR_Type to = op->type, arg = from, result = to;
    ArchMLValue d = c->map[op->result], raw = d;
    const char *name;
    if (c_int(from)) {
        arg = ir_type(from.kind == IR_TYPE_SINT ? IR_TYPE_SINT : IR_TYPE_UINT,64,0);
        a = c_integer_extend(c,a,from);
        name = from.kind == IR_TYPE_SINT ? (to.width == 32 ? "__floatdisf" : "__floatdidf") :
               (to.width == 32 ? "__floatundisf" : "__floatundidf");
    } else if (c_int(to)) {
        result = ir_type(to.kind == IR_TYPE_SINT ? IR_TYPE_SINT : IR_TYPE_UINT,64,0);
        name = to.kind == IR_TYPE_SINT ? (from.width == 32 ? "__fixsfdi" : "__fixdfdi") :
               (from.width == 32 ? "__fixunssfdi" : "__fixunsdfdi");
        if (to.width < 64) raw = c_value(c,ARCHML_MIR_I64);
    } else {
        name = from.width == 32 ? "__extendsfdf2" : "__truncdfsf2";
    }
    return c_soft_call(c,name,result,raw,&arg,&a,1) && (raw == d || c_norm(c,d,raw,to));
}

static int c_convert(TAC_C *c, const IR_Operation *op, ArchMLValue a, IR_Type from)
{
    const IR_Type to = op->type;
    const ArchMLMIRType src = c_type(from), dst = c_type(to);
    const ArchMLValue d = c->map[op->result];
    if (ir_type_equal(from, to)) return c_copy(c, d, a);
    if (src == ARCHML_MIR_PTR && dst == ARCHML_MIR_PTR) return c_copy(c, d, a);
    if (to.kind == IR_TYPE_BOOL) {
        ArchMLValue z, eq;
        if (src == ARCHML_MIR_PTR) {
            a = c_tmp(c, ARCHML_MIR_I64, ARCHML_MIR_PTR_TO_INT, a, ARCHML_MIR_NONE, 0);
            z = c_zero(c, ARCHML_MIR_I64);
            eq = c_tmp(c, ARCHML_MIR_I64, ARCHML_MIR_EQ, a, z, 0);
        } else {
            z = c_zero(c, src);
            eq = c_tmp(c, ARCHML_MIR_I64, src == ARCHML_MIR_I64 ? ARCHML_MIR_EQ : ARCHML_MIR_FEQ,
                       a, z, 0);
        }
        z = c_zero(c, ARCHML_MIR_I64);
        return c_emit(c, ARCHML_MIR_EQ, d, eq, z, 0);
    }
    if (c_int(from) && c_int(to)) {
        a = c_integer_extend(c, a, from);
        return c_norm(c, d, a, to);
    }
    if (src == ARCHML_MIR_PTR && dst == ARCHML_MIR_I64)
        return c_result(c, op, ARCHML_MIR_PTR_TO_INT, a, ARCHML_MIR_NONE, 0);
    if (src == ARCHML_MIR_I64 && dst == ARCHML_MIR_PTR)
        return c_emit(c, ARCHML_MIR_INT_TO_PTR, d, c_integer_extend(c, a, from), ARCHML_MIR_NONE, 0);
    if (src == ARCHML_MIR_PTR || dst == ARCHML_MIR_PTR)
        return c_bad(c, ARCHML_BACKEND_UNSUPPORTED, "C scalar pointer/float conversion is unsupported");
    if (c->rv64) return c_soft_convert(c, op, a, from);
    if (src == ARCHML_MIR_I64) {
        a = c_integer_extend(c, a, from);
        return c_emit(c, from.kind == IR_TYPE_SINT ? ARCHML_MIR_SITOFP : ARCHML_MIR_UITOFP,
                      d, a, ARCHML_MIR_NONE, 0);
    }
    if (dst == ARCHML_MIR_I64)
        return c_result(c, op, to.kind == IR_TYPE_SINT ? ARCHML_MIR_FPTOSI : ARCHML_MIR_FPTOUI,
                        a, ARCHML_MIR_NONE, 0);
    return c_emit(c, ARCHML_MIR_FCAST, d, a, ARCHML_MIR_NONE, 0);
}

static int c_binary(TAC_C *c, const IR_Operation *op)
{
    ArchMLValue a = c_input(c, op, 0), b = c_input(c, op, 1);
    IR_Type t = c_input_type(c, op, 0);
    ArchMLMIROpcode code = 0;
    if (op->kind == IR_OP_PTR_ADD) {
        return c_emit(c, ARCHML_MIR_PTR_ADD, c->map[op->result], a,
                      c_integer_extend(c, b, c_input_type(c, op, 1)), 0);
    }
    if (t.kind == IR_TYPE_ADDRESS) {
        if (op->kind != IR_OP_EQ && op->kind != IR_OP_LT)
            return c_bad(c, ARCHML_BACKEND_INVALID, "pointer arithmetic requires ptr_add or conversion");
        a = c_tmp(c, ARCHML_MIR_I64, ARCHML_MIR_PTR_TO_INT, a, ARCHML_MIR_NONE, 0);
        b = c_tmp(c, ARCHML_MIR_I64, ARCHML_MIR_PTR_TO_INT, b, ARCHML_MIR_NONE, 0);
        code = op->kind == IR_OP_EQ ? ARCHML_MIR_EQ : ARCHML_MIR_ULT;
    } else if (t.kind == IR_TYPE_FLOAT) {
        switch (op->kind) {
        case IR_OP_ADD: code = ARCHML_MIR_FADD; break;
        case IR_OP_SUB: code = ARCHML_MIR_FSUB; break;
        case IR_OP_MUL: code = ARCHML_MIR_FMUL; break;
        case IR_OP_DIV: code = ARCHML_MIR_FDIV; break;
        case IR_OP_EQ: code = ARCHML_MIR_FEQ; break;
        case IR_OP_LT: code = ARCHML_MIR_FLT; break;
        default: break;
        }
    } else {
        const int sign = t.kind == IR_TYPE_SINT;
        switch (op->kind) {
        case IR_OP_ADD: code = ARCHML_MIR_ADD; break;
        case IR_OP_SUB: code = ARCHML_MIR_SUB; break;
        case IR_OP_MUL: code = ARCHML_MIR_MUL; break;
        case IR_OP_AND: code = ARCHML_MIR_AND; break;
        case IR_OP_OR: code = ARCHML_MIR_OR; break;
        case IR_OP_XOR: code = ARCHML_MIR_XOR; break;
        case IR_OP_SHL: code = ARCHML_MIR_SHL; break;
        case IR_OP_LSHR: code = ARCHML_MIR_LSHR; break;
        case IR_OP_ASHR: code = ARCHML_MIR_ASHR; a = c_signed(c, a, t); break;
        case IR_OP_EQ: code = ARCHML_MIR_EQ; break;
        case IR_OP_LT:
            if (t.kind == IR_TYPE_BITS) break; /* Require explicit signedness. */
            code = sign ? ARCHML_MIR_SLT : ARCHML_MIR_ULT;
            if (sign) { a = c_signed(c, a, t); b = c_signed(c, b, t); }
            break;
        case IR_OP_DIV: case IR_OP_REM:
            if (t.kind != IR_TYPE_SINT && t.kind != IR_TYPE_UINT) break;
            if (sign) { a = c_signed(c, a, t); b = c_signed(c, b, t); }
            code = op->kind == IR_OP_DIV ? (sign ? ARCHML_MIR_DIV_S : ARCHML_MIR_DIV_U)
                                       : (sign ? ARCHML_MIR_REM_S : ARCHML_MIR_REM_U);
            break;
        default: break;
        }
    }
    if (!code) return c_bad(c, ARCHML_BACKEND_UNSUPPORTED, "no C scalar primitive for operation/type");
    if (c->rv64 && (code == ARCHML_MIR_FADD || code == ARCHML_MIR_FSUB ||
                    code == ARCHML_MIR_FMUL || code == ARCHML_MIR_FDIV)) {
        IR_Type args[2] = {t,t}; ArchMLValue values[2] = {a,b};
        const char *name = code == ARCHML_MIR_FADD ? (t.width == 32 ? "__addsf3" : "__adddf3") :
                           code == ARCHML_MIR_FSUB ? (t.width == 32 ? "__subsf3" : "__subdf3") :
                           code == ARCHML_MIR_FMUL ? (t.width == 32 ? "__mulsf3" : "__muldf3") :
                           t.width == 32 ? "__divsf3" : "__divdf3";
        return c_soft_call(c,name,t,c->map[op->result],args,values,2);
    }
    return c_result(c, op, code, a, b, 0);
}

static ArchMLMIROpcode c_memop(IR_Type type, int store)
{
    if (type.kind == IR_TYPE_ADDRESS) return store ? ARCHML_MIR_STORE_PTR : ARCHML_MIR_LOAD_PTR;
    if (type.kind == IR_TYPE_FLOAT) return store ? ARCHML_MIR_FSTORE : ARCHML_MIR_FLOAD;
    if (!c_int(type)) return 0;
    /* Internal bit pattern is canonical, hence always use zero-extending
     * narrow loads; signedness is recovered when operating/converting. */
    switch (type.kind == IR_TYPE_BOOL ? 8 : type.width) {
    case 8: return store ? ARCHML_MIR_STORE8 : ARCHML_MIR_LOAD_U8;
    case 16: return store ? ARCHML_MIR_STORE16 : ARCHML_MIR_LOAD_U16;
    case 32: return store ? ARCHML_MIR_STORE32 : ARCHML_MIR_LOAD_U32;
    case 64: return store ? ARCHML_MIR_STORE : ARCHML_MIR_LOAD;
    default: return 0;
    }
}

static int c_memory(TAC_C *c, const IR_Operation *op)
{
    const int store = op->kind == IR_OP_STORE;
    IR_Type type;
    ArchMLMIROpcode code;
    if (op->input_count != (store ? 2u : 1u) ||
        c_input_type(c, op, 0).kind != IR_TYPE_ADDRESS)
        return c_bad(c, ARCHML_BACKEND_INVALID, "C scalar memory operation expects address[, value]");
    type = store ? c_input_type(c, op, 1) : op->type;
    code = c_memop(type, store);
    if (!code) return c_bad(c, ARCHML_BACKEND_UNSUPPORTED, "C scalar memory access width/type");
    if (store)
        return c_emit(c, code, ARCHML_MIR_NONE, c_input(c, op, 0), c_input(c, op, 1), 0);
    return c_result(c, op, code, c_input(c, op, 0), ARCHML_MIR_NONE, 0);
}

static int c_call(TAC_C *c, const IR_Operation *op)
{
    const char *name = c->p->strings + op->text_offset;
    const IR_Type *params = NULL;
    IR_Type result;
    size_t n, i;
    ArchMLValue *args = c->args + c->arg_count, d = ARCHML_MIR_NONE;
    ArchMLValue raw = ARCHML_MIR_NONE;
    int normalize;
    if (!strcmp(name, c->f.name)) {
        n = c->f.param_count; params = c->self_params; result = c->result;
    } else {
        const ArchMLTACImport *imp = NULL;
        for (i = 0; i < c->env->import_count; ++i)
            if (!strcmp(name, c->env->imports[i].name)) { imp = &c->env->imports[i]; break; }
        if (!imp) return c_bad(c, ARCHML_BACKEND_INVALID, "call has no declared C scalar signature");
        n = imp->param_count; params = imp->params; result = imp->result;
    }
    if (n != op->input_count || !ir_type_equal(result, op->type))
        return c_bad(c, ARCHML_BACKEND_INVALID, "C scalar call signature result/arity mismatch");
    if (n > c->p->input_count - c->arg_count)
        return c_bad(c, ARCHML_BACKEND_INTERNAL, "C scalar call argument arena exhausted");
    for (i = 0; i < n; ++i) {
        if (!ir_type_equal(params[i], c_input_type(c, op, i)))
            return c_bad(c, ARCHML_BACKEND_INVALID, "C scalar call argument type mismatch");
        args[i] = c_outgoing(c, c_input(c, op, i), params[i]);
    }
    c->arg_count += n;
    normalize = c_int(result) && result.width < 64;
    if (op->result != IR_TEMP_NONE) {
        d = c->map[op->result];
        raw = normalize ? c_value(c, ARCHML_MIR_I64) : d;
    }
    if (!c_emit(c, ARCHML_MIR_CALL, raw, ARCHML_MIR_NONE, ARCHML_MIR_NONE, 0)) return 0;
    c->insts[c->inst_count - 1].symbol = name;
    c->insts[c->inst_count - 1].args = n ? args : NULL;
    c->insts[c->inst_count - 1].arg_count = n;
    return !normalize || c_norm(c, d, raw, result);
}

/* Verify the entire effect chain before erasing it into ordered MIR memory
 * operations. A single domain models all effects; each nonentry block has
 * exactly one effect phi with incoming value equal to its predecessor's
 * final token. Reject forks/stale tokens, missing start/phi and mismatched
 * predecessor chains, including loop backedges. */
static int c_effects(TAC_C *c)
{
    size_t b, i;
    int active = 0;
    for (i = 0; i < c->p->operation_count; ++i) {
        const IR_Operation *op = &c->p->operations[i];
        if (op->type.kind == IR_TYPE_EFFECT || op->effect_in != IR_TEMP_NONE || op->effect_out != IR_TEMP_NONE)
            active = 1;
    }
    if (!active) return 1;
    for (b = 0; b < c->p->block_count; ++b) {
        IR_Temp token = IR_TEMP_NONE;
        const IR_BasicBlock *block = &c->p->blocks[b];
        c->block = b;
        for (i = 0; i < block->operation_count; ++i) {
            const IR_Operation *op = &c->p->operations[block->first_operation + i];
            c->operation = block->first_operation + i;
            if (op->type.kind == IR_TYPE_EFFECT) {
                size_t j;
                if (op->type.domain || token != IR_TEMP_NONE || op->result == IR_TEMP_NONE ||
                    op->kind != (b ? IR_OP_PHI : IR_OP_EFFECT_START))
                    return c_bad(c, ARCHML_BACKEND_INVALID, "C scalar requires one linear domain-zero effect chain per block");
                for (j = 0; j < op->input_count; ++j) {
                    const IR_Input *in = &c->p->inputs[op->first_input + j];
                    const IR_BasicBlock *pred = &c->p->blocks[in->predecessor];
                    const IR_Operation *term = &c->p->operations[pred->first_operation + pred->operation_count - 1];
                    if (term->effect_in != in->temp)
                        return c_bad(c, ARCHML_BACKEND_INVALID, "effect phi does not consume predecessor's final effect token");
                }
                token = op->result;
            }
            if (op->kind == IR_OP_CALL || op->kind == IR_OP_LOAD || op->kind == IR_OP_STORE) {
                if (token == IR_TEMP_NONE || op->effect_in != token || op->effect_out == IR_TEMP_NONE)
                    return c_bad(c, ARCHML_BACKEND_INVALID, "stale or absent C scalar effect token");
                token = op->effect_out;
            }
            if (i + 1 == block->operation_count && (token == IR_TEMP_NONE || op->effect_in != token))
                return c_bad(c, ARCHML_BACKEND_INVALID, "terminator must consume block's final C scalar effect token");
        }
    }
    return 1;
}

static int c_symbol(const char *name)
{
    size_t i;
    if (!name) return 0;
    for (i = 0; i <= 255; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (!ch) return i != 0;
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_' ||
              (i && ch >= '0' && ch <= '9'))) return 0;
    }
    return 0;
}

static int c_declarations(TAC_C *c)
{
    size_t i, j, at = 0;
    for (i = 0; i < c->env->import_count; ++i) {
        const ArchMLTACImport *imp = &c->env->imports[i];
        ArchMLMIRImport *m = &c->imports[i];
        if (!c_symbol(imp->name) || !strcmp(imp->name, c->f.name) ||
            imp->param_count > TAC_MAX_PARAMS || (imp->param_count && !imp->params) ||
            !c_result_abi(imp->result))
            return c_bad(c, ARCHML_BACKEND_INVALID, "invalid C scalar external declaration");
        for (j = 0; j < i; ++j)
            if (!strcmp(imp->name, c->imports[j].name))
                return c_bad(c, ARCHML_BACKEND_INVALID, "duplicate C scalar external declaration");
        *m = (ArchMLMIRImport){ .name = imp->name, .result = c_type(imp->result),
              .params = imp->param_count ? c->import_types + at : NULL, .param_count = imp->param_count };
        for (j = 0; j < imp->param_count; ++j) {
            if (!c_abi(imp->params[j]))
                return c_bad(c, ARCHML_BACKEND_UNSUPPORTED, "external parameter has no C scalar ABI");
            c->import_types[at++] = c_type(imp->params[j]);
        }
    }
    return 1;
}

/* Allocate all raw ABI parameter IDs before internal SSA results. Preassign
 * each result independently of block order, preserving forward phi edges.
 * Effect tokens receive no machine-register ID. */
static int c_preassign(TAC_C *c)
{
    size_t b, i;
    int has_return = 0;
    c->result = ir_type(IR_TYPE_VOID, 0, 0);
    for (i = 0; i < c->p->temporary_count; ++i) c->map[i] = ARCHML_MIR_NONE;
    for (i = 0; i < c->p->blocks[0].operation_count; ++i) {
        const IR_Operation *op = &c->p->operations[c->p->blocks[0].first_operation + i];
        if (op->kind != IR_OP_PARAMETER) break;
        c->block = 0; c->operation = c->p->blocks[0].first_operation + i;
        if (i == TAC_MAX_PARAMS || !c_abi(op->type))
            return c_bad(c, ARCHML_BACKEND_UNSUPPORTED, "parameter outside C scalar ABI");
        c->self_params[i] = op->type;
        c->map[op->result] = c_value(c, c_type(op->type));
        ++c->f.param_count;
    }
    for (b = 0; b < c->p->block_count; ++b) {
        const IR_BasicBlock *bb = &c->p->blocks[b];
        size_t phis = 0;
        c->block = b;
        if (tac_cancelled(c->options)) return c_bad(c, ARCHML_BACKEND_CANCELLED, "native compilation cancelled");
        for (i = 0; i < bb->operation_count; ++i) {
            const IR_Operation *op = &c->p->operations[bb->first_operation + i];
            ArchMLMIRType type = c_type(op->type);
            c->operation = bb->first_operation + i;
            if (op->kind != IR_OP_CONSTANT && op->kind != IR_OP_FRAME_ADDR && op->immediate)
                return c_bad(c, ARCHML_BACKEND_INVALID, "unexpected C scalar immediate");
            if (op->kind == IR_OP_PARAMETER) {
                if (b || i >= c->f.param_count) return c_bad(c, ARCHML_BACKEND_INVALID, "parameters must precede entry instructions");
                if (c_int(op->type) && op->type.width < 64)
                    c->map[op->result] = c_value(c, type);
                continue;
            }
            if (op->kind == IR_OP_PHI && (!b || i != phis++))
                return c_bad(c, ARCHML_BACKEND_INVALID, "phis must precede all nonentry instructions");
            if (op->type.kind == IR_TYPE_EFFECT) {
                if (op->kind != IR_OP_PHI && op->kind != IR_OP_EFFECT_START)
                    return c_bad(c, ARCHML_BACKEND_INVALID, "unexpected C scalar effect result");
                continue;
            }
            if (op->result != IR_TEMP_NONE) {
                if (!type) return c_bad(c, ARCHML_BACKEND_UNSUPPORTED, "temporary outside C scalar type profile");
                c->map[op->result] = c_value(c, type);
            }
            if (op->kind == IR_OP_RETURN) {
                IR_Type result = op->input_count ? c_input_type(c, op, 0) : ir_type(IR_TYPE_VOID, 0, 0);
                if (!c_result_abi(result)) return c_bad(c, ARCHML_BACKEND_UNSUPPORTED, "return outside C scalar ABI");
                if (has_return && !ir_type_equal(result, c->result))
                    return c_bad(c, ARCHML_BACKEND_INVALID, "C scalar return types differ");
                c->result = result; has_return = 1;
            }
        }
    }
    c->f.result = c_type(c->result);
    return c->status == ARCHML_BACKEND_OK;
}

static int c_edge(TAC_C *c, ArchMLMIREdge *edge, IR_Block target)
{
    size_t i;
    const IR_BasicBlock *bb = &c->p->blocks[target];
    edge->target = target;
    edge->args = c->args + c->arg_count;
    for (i = 0; i < bb->operation_count; ++i) {
        size_t j;
        const IR_Operation *op = &c->p->operations[bb->first_operation + i];
        if (op->kind != IR_OP_PHI) break;
        if (op->type.kind == IR_TYPE_EFFECT) continue;
        for (j = 0; j < op->input_count; ++j) {
            const IR_Input *in = &c->p->inputs[op->first_input + j];
            if (in->predecessor != c->block) continue;
            if (c->arg_count >= c->p->input_count)
                return c_bad(c, ARCHML_BACKEND_INTERNAL, "C scalar phi argument arena exhausted");
            c->args[c->arg_count++] = c->map[in->temp];
            ++edge->arg_count; break;
        }
        if (j == op->input_count) return c_bad(c, ARCHML_BACKEND_INTERNAL, "missing verified phi input");
    }
    if (!edge->arg_count) edge->args = NULL;
    return 1;
}

static int c_build(TAC_C *c)
{
    size_t b, i;
    for (b = 0; b < c->p->block_count; ++b) {
        const IR_BasicBlock *bb = &c->p->blocks[b];
        ArchMLMIRBlock *block = &c->blocks[b];
        c->block = b; block->params = c->params + c->param_count;
        block->insts = c->insts + c->inst_count;
        if (tac_cancelled(c->options)) return c_bad(c, ARCHML_BACKEND_CANCELLED, "native compilation cancelled");
        for (i = 0; i < bb->operation_count; ++i) {
            const IR_Operation *op = &c->p->operations[bb->first_operation + i];
            ArchMLValue d = op->result == IR_TEMP_NONE ? ARCHML_MIR_NONE : c->map[op->result];
            c->operation = bb->first_operation + i;
            if (op->type.kind == IR_TYPE_EFFECT) continue;
            switch (op->kind) {
            case IR_OP_PARAMETER:
                if (d != (ArchMLValue)i) (void)c_norm(c, d, (ArchMLValue)i, op->type);
                break;
            case IR_OP_PHI:
                c->params[c->param_count++] = d; ++block->param_count; break;
            case IR_OP_CONSTANT:
                if (op->type.kind == IR_TYPE_ADDRESS) {
                    ArchMLValue a;
                    if (op->immediate) return c_bad(c, ARCHML_BACKEND_UNSUPPORTED, "only null address constants are admitted; use explicit conversion");
                    a = c_zero(c, ARCHML_MIR_I64);
                    (void)c_emit(c, ARCHML_MIR_INT_TO_PTR, d, a, ARCHML_MIR_NONE, 0);
                } else {
                    (void)c_emit(c, op->type.kind == IR_TYPE_FLOAT ? ARCHML_MIR_FCONST : ARCHML_MIR_CONST,
                                 d, ARCHML_MIR_NONE, ARCHML_MIR_NONE, op->immediate);
                }
                break;
            case IR_OP_COPY: (void)c_copy(c, d, c_input(c, op, 0)); break;
            case IR_OP_CONVERT: (void)c_convert(c, op, c_input(c, op, 0), c_input_type(c, op, 0)); break;
            case IR_OP_FNEG: (void)c_emit(c, ARCHML_MIR_FNEG, d, c_input(c, op, 0), ARCHML_MIR_NONE, 0); break;
            case IR_OP_FRAME_ADDR:
                (void)c_emit(c, ARCHML_MIR_FRAME_ADDR, d, ARCHML_MIR_NONE, ARCHML_MIR_NONE, op->immediate); break;
            case IR_OP_GLOBAL_ADDR:
                if (c_emit(c, ARCHML_MIR_GLOBAL_ADDR, d, ARCHML_MIR_NONE, ARCHML_MIR_NONE, 0))
                    c->insts[c->inst_count - 1].symbol = c->p->strings + op->text_offset;
                break;
            case IR_OP_LOAD: case IR_OP_STORE: (void)c_memory(c, op); break;
            case IR_OP_CALL: (void)c_call(c, op); break;
            case IR_OP_BRANCH: case IR_OP_COND_BRANCH:
                block->term = (ArchMLMIRTerm){ .kind = op->kind == IR_OP_BRANCH ? ARCHML_MIR_BR : ARCHML_MIR_CBR,
                    .value = op->kind == IR_OP_COND_BRANCH ? c_input(c, op, 0) : ARCHML_MIR_NONE };
                if (!c_edge(c, &block->term.yes, op->target_true)) return 0;
                if (op->kind == IR_OP_COND_BRANCH) {
                    if (op->target_true == op->target_false) block->term.no = block->term.yes;
                    else if (!c_edge(c, &block->term.no, op->target_false)) return 0;
                }
                break;
            case IR_OP_RETURN:
                block->term = (ArchMLMIRTerm){ .kind = ARCHML_MIR_RETURN, .value = op->input_count ?
                    c_outgoing(c, c_input(c, op, 0), c_input_type(c, op, 0)) : ARCHML_MIR_NONE };
                break;
            default: (void)c_binary(c, op); break;
            }
            if (c->status) return 0;
        }
    }
    return 1;
}

ArchMLBackendStatus archml_typed_tac_backend_compile_c_scalar(
    const IR_Program *program, const char *symbol, const ArchMLTACEnvironment *environment,
    const ArchMLBackendOptions *options, unsigned flags, ArchMLBackendArtifact *artifact,
    ArchMLBackendDiagnostic *diagnostic)
{
    const ArchMLTACEnvironment empty = {0};
    TAC_C c = { .p = program, .env = environment ? environment : &empty,
        .options = options, .diag = diagnostic, .block = SIZE_MAX, .operation = SIZE_MAX };
    ArchMLMIRModule module = { .version = ARCHML_MIR_SCHEMA_VERSION, .functions = &c.f, .function_count = 1 };
    IR_Diagnostic ir_diag;
    if (!program || !c_symbol(symbol) || !artifact || artifact->data || artifact->size)
        return tac_error(diagnostic, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_INPUT,
                         SIZE_MAX, SIZE_MAX, "typed TAC program, symbol and empty artifact required");
    if (tac_cancelled(options))
        return tac_error(diagnostic, ARCHML_BACKEND_CANCELLED, ARCHML_BACKEND_INPUT,
                         SIZE_MAX, SIZE_MAX, "native compilation cancelled");
    c.status = tac_preflight(program, diagnostic);
    if (c.status) return c.status;
    if (!ir_verify(program, &ir_diag)) {
        size_t b = ir_diag.operation < program->operation_count ? program->operations[ir_diag.operation].block : SIZE_MAX;
        return tac_error(diagnostic, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_VERIFY, b, ir_diag.operation, ir_diag.message);
    }
    if (c.env->import_count > TAC_C_MAX_IMPORTS || c.env->global_count > TAC_C_MAX_IMPORTS || c.env->local_count > TAC_MAX_VALUES ||
        (c.env->import_count && !c.env->imports) || (c.env->global_count && !c.env->globals) ||
        (c.env->local_count && !c.env->locals))
        return tac_error(diagnostic, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_INPUT,
                         SIZE_MAX, SIZE_MAX, "invalid C scalar environment storage/count");
    c.f.name = symbol; c.f.block_count = program->block_count;
    c.f.locals = c.env->locals; c.f.local_count = c.env->local_count;
    c.rv64 = !strncmp(archml_backend_target(), "RISCV64", 7);
    c.f.blocks = c.blocks = calloc(program->block_count, sizeof *c.blocks);
    c.f.types = c.types = malloc(TAC_C_MAX_MIR_VALUES * sizeof *c.types);
    c.insts = malloc(TAC_C_MAX_INSTRUCTIONS * sizeof *c.insts);
    c.map = malloc((program->temporary_count ? program->temporary_count : 1) * sizeof *c.map);
    c.params = malloc(TAC_MAX_VALUES * sizeof *c.params);
    c.args = malloc((program->input_count ? program->input_count : 1) * sizeof *c.args);
    module.imports = c.imports = calloc(TAC_C_MAX_IMPORTS, sizeof *c.imports);
    c.import_types = malloc(TAC_C_MAX_IMPORTS * TAC_MAX_PARAMS * sizeof *c.import_types);
    module.import_count = c.env->import_count;
    module.globals = c.env->globals; module.global_count = c.env->global_count;
    if (!c.blocks || !c.types || !c.insts || !c.map || !c.params || !c.args || !c.imports || !c.import_types)
        c_bad(&c, ARCHML_BACKEND_NOMEM, "cannot allocate C scalar native adapter tables");
    else if (c_declarations(&c) && c_effects(&c) && c_preassign(&c) && c_build(&c))
        c.status = archml_backend_compile_ex(&module, options, flags, artifact, diagnostic);
    free(c.import_types); free(c.imports); free(c.args); free(c.params); free(c.map);
    free(c.insts); free(c.types); free(c.blocks);
    return c.status;
}
