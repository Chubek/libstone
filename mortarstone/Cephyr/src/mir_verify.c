#include "mir_verify.h"

#include <NativeInternal.h>
#include <stdio.h>
#include <string.h>

/* The shared verifier uses only stack alignment from the ABI record. All
 * supported Cephyr native LP64 providers have 16-byte stack alignment. */
const ANABI an_abi = {.stack_align = 16};

int an_error(ANContext *ctx, ArchonBackendStatus status, const char *message)
{
    ArchonBackendDiagnostic *diagnostic = ctx->diag;
    if (diagnostic->status == ARCHON_BACKEND_OK) {
        diagnostic->status = status;
        diagnostic->stage = ctx->stage;
        diagnostic->function = ctx->function;
        diagnostic->block = ctx->block;
        diagnostic->instruction = ctx->instruction;
        strncpy(diagnostic->message, message, sizeof(diagnostic->message) - 1);
        diagnostic->message[sizeof(diagnostic->message) - 1] = '\0';
    }
    return 0;
}

int an_continue(ANContext *ctx)
{
    return ctx->diag->status == ARCHON_BACKEND_OK;
}

const char *cephyr_mir_contract_name(CephyrMIRContract contract)
{
    switch (contract) {
    case CEPHYR_MIR_CONTRACT_OK:
        return "mir.contract.ok";
    case CEPHYR_MIR_CONTRACT_BLOCK_SHAPE:
        return "mir.contract.block-shape";
    case CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY:
        return "mir.contract.terminator-arity";
    case CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS:
        return "mir.contract.block-parameters";
    case CEPHYR_MIR_CONTRACT_EFFECT_CHAIN:
        return "mir.contract.effect-chain";
    case CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY:
        return "mir.contract.successor-arity";
    }
    return "mir.contract.unknown";
}

/* Report a contract violation with a stable prefix. The contract name comes
 * first so a consumer can classify the rejection without parsing prose, and
 * the location suffix is bounded by the diagnostic message size. */
static int contract_error(ANContext *ctx, CephyrMIRContract contract,
    size_t function, size_t block, size_t instruction, const char *detail)
{
    char message[192];
    const char *where = block == SIZE_MAX ? "function" : "block";
    if (function == SIZE_MAX)
        (void)snprintf(message, sizeof(message), "%s: %s",
            cephyr_mir_contract_name(contract), detail);
    else if (block == SIZE_MAX)
        (void)snprintf(message, sizeof(message), "%s: %s in function %zu",
            cephyr_mir_contract_name(contract), detail, function);
    else if (instruction == SIZE_MAX)
        (void)snprintf(message, sizeof(message), "%s: %s in %s %zu of function %zu",
            cephyr_mir_contract_name(contract), detail, where, block, function);
    else
        (void)snprintf(message, sizeof(message), "%s: %s at instruction %zu in %s %zu of function %zu",
            cephyr_mir_contract_name(contract), detail, instruction, where, block, function);
    ctx->function = function;
    ctx->block = block;
    ctx->instruction = instruction;
    return an_error(ctx, ARCHON_BACKEND_INVALID, message);
}

/* Terminator data-input arity: br = 0, cbr = 1, ret <= 1, trap = 0. The wire
 * terminator carries at most one value, so the upper bounds hold by
 * construction and only presence has to be checked. */
static int terminator_arity_ok(const ArchonMIRFunction *fn, const ArchonMIRTerm *term)
{
    switch (term->kind) {
    case ARCHON_MIR_BR:
    case ARCHON_MIR_TRAP:
        return term->value == ARCHON_MIR_NONE;
    case ARCHON_MIR_CBR:
        return term->value != ARCHON_MIR_NONE;
    case ARCHON_MIR_RETURN:
        return fn->result == ARCHON_MIR_VOID ? term->value == ARCHON_MIR_NONE
                                             : term->value != ARCHON_MIR_NONE;
    default:
        return 0;
    }
}

static size_t wire_edge_count(const ArchonMIRTerm *term)
{
    return term->kind == ARCHON_MIR_CBR ? 2u : term->kind == ARCHON_MIR_BR ? 1u : 0u;
}

static const ArchonMIREdge *wire_edge(const ArchonMIRTerm *term, size_t i)
{
    return i ? &term->no : &term->yes;
}

/* Structural contracts over the parsed wire model. The wire format has no
 * region nodes and no explicit effect edges, so BLOCK_SHAPE reduces to "one
 * known terminator per block" and EFFECT_CHAIN holds by construction. */
static int check_contracts(ANContext *ctx, const ArchonMIRModule *module,
    CephyrMIRContract *violated)
{
    size_t f, b, i, j;

    *violated = CEPHYR_MIR_CONTRACT_OK;
    for (f = 0; f < module->function_count; ++f) {
        const ArchonMIRFunction *fn = &module->functions[f];
        if (!fn->block_count) {
            *violated = CEPHYR_MIR_CONTRACT_BLOCK_SHAPE;
            return contract_error(ctx, *violated, f, SIZE_MAX, SIZE_MAX,
                "function has no blocks");
        }
        for (b = 0; b < fn->block_count; ++b) {
            const ArchonMIRBlock *bb = &fn->blocks[b];
            const ArchonMIRTerm *term = &bb->term;

            /* BLOCK_SHAPE: exactly one terminator, of a known kind. */
            if (term->kind != ARCHON_MIR_RETURN && term->kind != ARCHON_MIR_BR &&
                term->kind != ARCHON_MIR_CBR && term->kind != ARCHON_MIR_TRAP) {
                *violated = CEPHYR_MIR_CONTRACT_BLOCK_SHAPE;
                return contract_error(ctx, *violated, f, b, SIZE_MAX,
                    "block does not have exactly one known terminator");
            }

            /* BLOCK_PARAMETERS: the count describes the range exactly, every
             * entry is a distinct in-range value, and entry has none. */
            if ((bb->param_count && !bb->params) || bb->param_count > fn->value_count) {
                *violated = CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS;
                return contract_error(ctx, *violated, f, b, SIZE_MAX,
                    "block parameter count does not describe a parameters range");
            }
            if (!b && bb->param_count) {
                *violated = CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS;
                return contract_error(ctx, *violated, f, b, SIZE_MAX,
                    "entry block has block parameters");
            }
            for (i = 0; i < bb->param_count; ++i) {
                if (bb->params[i] >= fn->value_count) {
                    *violated = CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS;
                    return contract_error(ctx, *violated, f, b, SIZE_MAX,
                        "block parameter is outside the value table");
                }
                /* ABI parameters are values [0, param_count); a block
                 * parameter that aliases one would be a second definition. */
                if (bb->params[i] < fn->param_count) {
                    *violated = CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS;
                    return contract_error(ctx, *violated, f, b, SIZE_MAX,
                        "block parameter redefines an ABI parameter");
                }
                for (j = 0; j < i; ++j)
                    if (bb->params[j] == bb->params[i]) {
                        *violated = CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS;
                        return contract_error(ctx, *violated, f, b, SIZE_MAX,
                            "block parameter is repeated");
                    }
            }

            /* TERMINATOR_ARITY: data-input arity matches the opcode. */
            if (!terminator_arity_ok(fn, term)) {
                *violated = CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY;
                return contract_error(ctx, *violated, f, b, SIZE_MAX,
                    "terminator data-input arity does not match its opcode");
            }

            /* SUCCESSOR_ARITY: every active successor passes exactly as many
             * arguments as the destination block declares parameters. */
            for (i = 0; i < wire_edge_count(term); ++i) {
                const ArchonMIREdge *edge = wire_edge(term, i);
                if (!edge->target || edge->target >= fn->block_count) {
                    *violated = CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY;
                    return contract_error(ctx, *violated, f, b, SIZE_MAX,
                        "successor does not target a known block");
                }
                if ((edge->arg_count && !edge->args) ||
                    edge->arg_count != fn->blocks[edge->target].param_count) {
                    *violated = CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY;
                    return contract_error(ctx, *violated, f, b, SIZE_MAX,
                        "successor argument count does not match the destination block");
                }
            }
        }
    }
    return 1;
}

ArchonBackendStatus cephyr_mir_check_contracts(const ArchonMIRModule *module,
    CephyrMIRContract *violated, ArchonBackendDiagnostic *diagnostic)
{
    ArchonBackendDiagnostic local;
    ANContext ctx = {.options = NULL, .diag = &local, .stage = ARCHON_BACKEND_VERIFY,
        .function = SIZE_MAX, .block = SIZE_MAX, .instruction = SIZE_MAX, .flags = 0};
    CephyrMIRContract failed = CEPHYR_MIR_CONTRACT_OK;
    memset(&local, 0, sizeof(local));
    if (!module) {
        ctx.function = SIZE_MAX;
        (void)contract_error(&ctx, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE, SIZE_MAX,
            SIZE_MAX, SIZE_MAX, "missing MachineIR module");
        failed = CEPHYR_MIR_CONTRACT_BLOCK_SHAPE;
    } else if (module->version != ARCHON_MIR_SCHEMA_VERSION) {
        (void)contract_error(&ctx, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE, SIZE_MAX,
            SIZE_MAX, SIZE_MAX, "unsupported MachineIR version");
        failed = CEPHYR_MIR_CONTRACT_BLOCK_SHAPE;
    } else if (!check_contracts(&ctx, module, &failed)) {
        /* check_contracts already published the diagnostic. */
    }
    if (violated)
        *violated = failed;
    if (diagnostic)
        *diagnostic = local;
    return local.status;
}

static int symbol_head(unsigned char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_';
}

int an_symbol(const char *name)
{
    size_t i;
    if (!name || !symbol_head((unsigned char)name[0]))
        return 0;
    for (i = 1; i <= 255; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (ch == '\0')
            return 1;
        if (!symbol_head(ch) && (ch < '0' || ch > '9'))
            return 0;
    }
    return 0;
}

/* The shared MIR reader calls this private sink after parsing. The Archon
 * generated backend has a separate implementation in its own DSO. */
ArchonBackendStatus archon_backend_compile_ex(const ArchonMIRModule *module,
    const ArchonBackendOptions *options, unsigned flags,
    ArchonBackendArtifact *artifact, ArchonBackendDiagnostic *diagnostic)
{
    ANContext ctx = {.options = options, .diag = diagnostic, .stage = ARCHON_BACKEND_VERIFY,
        .function = SIZE_MAX, .block = SIZE_MAX, .instruction = SIZE_MAX, .flags = flags};
    (void)artifact;
    if (!an_verify(&ctx, module) && !diagnostic->status)
        an_error(&ctx, ARCHON_BACKEND_INTERNAL, "MachineIR verifier failed without a diagnostic");
    return diagnostic->status;
}

ArchonBackendStatus cephyr_verify_mir(const char *text, size_t size,
                                      ArchonBackendDiagnostic *diagnostic)
{
    ArchonBackendArtifact unused = {0};
    return archon_backend_compile_text(text, size, NULL, &unused, diagnostic);
}
