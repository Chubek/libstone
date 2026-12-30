/* ArchML runtime native backend. See MachineIR.md for operation contracts. */
#ifndef ARCHML_BACKEND_H
#define ARCHML_BACKEND_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ARCHML_BACKEND_ABI_VERSION 1u
#define ARCHML_MIR_SCHEMA_VERSION 1u
#define ARCHML_MIR_TEXT_MAX_BYTES (4u * 1024u * 1024u)
#define ARCHML_MIR_MAX_PARAMS 128u /* ABI parameters and call arguments. */
#define ARCHML_MIR_MAX_BLOCKS 4096u /* Includes dispatch and exit blocks. */
#define ARCHML_MIR_NONE UINT32_MAX
typedef uint32_t ArchMLValue;
typedef enum {
    ARCHML_MIR_VOID = 0, ARCHML_MIR_I64, ARCHML_MIR_PTR, ARCHML_MIR_FUNC_PTR,
    ARCHML_MIR_F32, ARCHML_MIR_F64, ARCHML_MIR_F80, ARCHML_MIR_F128
} ArchMLMIRType;
typedef enum {
    ARCHML_MIR_CONST = 1, ARCHML_MIR_COPY,
    ARCHML_MIR_ADD, ARCHML_MIR_SUB, ARCHML_MIR_MUL,
    ARCHML_MIR_DIV_S, ARCHML_MIR_REM_S, ARCHML_MIR_DIV_U, ARCHML_MIR_REM_U,
    ARCHML_MIR_AND, ARCHML_MIR_OR, ARCHML_MIR_XOR,
    ARCHML_MIR_SHL, ARCHML_MIR_LSHR, ARCHML_MIR_ASHR,
    ARCHML_MIR_EQ, ARCHML_MIR_SLT, ARCHML_MIR_ULT,
    ARCHML_MIR_ADD_CHECKED_S, ARCHML_MIR_SUB_CHECKED_S, ARCHML_MIR_DIV_CHECKED_S,
    ARCHML_MIR_PTR_ADD, ARCHML_MIR_LOAD, ARCHML_MIR_STORE,
    ARCHML_MIR_FRAME_ADDR, ARCHML_MIR_GLOBAL_ADDR, ARCHML_MIR_CALL,
    ARCHML_MIR_FUNC_ADDR, ARCHML_MIR_CALL_INDIRECT,
    ARCHML_MIR_TRUNC, ARCHML_MIR_ZEXT, ARCHML_MIR_SEXT,
    ARCHML_MIR_MUL_CHECKED_S,
    /* Appended to preserve every MachineIR v1 opcode value above. */
    ARCHML_MIR_LOAD_S8, ARCHML_MIR_LOAD_U8,
    ARCHML_MIR_LOAD_S16, ARCHML_MIR_LOAD_U16,
    ARCHML_MIR_LOAD_S32, ARCHML_MIR_LOAD_U32,
    ARCHML_MIR_LOAD_PTR, ARCHML_MIR_LOAD_FUNC_PTR,
    ARCHML_MIR_STORE8, ARCHML_MIR_STORE16, ARCHML_MIR_STORE32,
    ARCHML_MIR_STORE_PTR, ARCHML_MIR_STORE_FUNC_PTR,
    ARCHML_MIR_PTR_TO_INT, ARCHML_MIR_INT_TO_PTR,
    ARCHML_MIR_FUNC_PTR_TO_INT, ARCHML_MIR_INT_TO_FUNC_PTR,
    /* IEEE binary32/binary64; requires a hardware FP provider. */
    ARCHML_MIR_FCONST, ARCHML_MIR_FLOAD, ARCHML_MIR_FSTORE,
    ARCHML_MIR_FNEG, ARCHML_MIR_FADD, ARCHML_MIR_FSUB, ARCHML_MIR_FMUL, ARCHML_MIR_FDIV,
    ARCHML_MIR_FEQ, ARCHML_MIR_FLT, ARCHML_MIR_FLE, ARCHML_MIR_FCAST,
    ARCHML_MIR_SITOFP, ARCHML_MIR_UITOFP, ARCHML_MIR_FPTOSI, ARCHML_MIR_FPTOUI,
    /* SysV AMD64: initialize a 24-byte va_list at pointer a. */
    ARCHML_MIR_AMD64_VA_START,
    ARCHML_MIR_AARCH64_VA_START,
    /* SysV AMD64 x87 operands are pointers to ten value bytes. Arithmetic
     * updates the first operand in place; comparisons return i64 0/1.
     * FROM writes to its pointer operand; TO returns f32/f64 or i64.
     * No operation accesses the six padding bytes of a long double object. */
    ARCHML_MIR_AMD64_X87_ADD, ARCHML_MIR_AMD64_X87_SUB,
    ARCHML_MIR_AMD64_X87_MUL, ARCHML_MIR_AMD64_X87_DIV,
    ARCHML_MIR_AMD64_X87_EQ, ARCHML_MIR_AMD64_X87_LT, ARCHML_MIR_AMD64_X87_LE,
    ARCHML_MIR_AMD64_X87_FROM_FP, ARCHML_MIR_AMD64_X87_TO_FP,
    ARCHML_MIR_AMD64_X87_FROM_SI, ARCHML_MIR_AMD64_X87_FROM_UI,
    ARCHML_MIR_AMD64_X87_TO_SI, ARCHML_MIR_AMD64_X87_TO_UI,
    /* RV64IM LP64: initialize a va_list cursor at pointer a. */
    ARCHML_MIR_RV64_VA_START,
    /* Lossless transport between x87 ABI values and their 64+16 value bits. */
    ARCHML_MIR_AMD64_X87_PACK, ARCHML_MIR_AMD64_X87_LOW, ARCHML_MIR_AMD64_X87_HIGH,
    ARCHML_MIR_F128_PACK, ARCHML_MIR_F128_LOW, ARCHML_MIR_F128_HIGH,
    ARCHML_MIR_STACK_ALLOC, ARCHML_MIR_STACK_FREE
} ArchMLMIROpcode;
typedef struct {
    ArchMLMIROpcode op;
    ArchMLValue dst, a, b;
    uint64_t imm;
    const char *symbol;
    const ArchMLValue *args;
    size_t arg_count;
} ArchMLMIRInst;
typedef struct {
    uint32_t target;
    const ArchMLValue *args;
    size_t arg_count;
} ArchMLMIREdge;
typedef enum {
    ARCHML_MIR_RETURN = 1, ARCHML_MIR_BR, ARCHML_MIR_CBR, ARCHML_MIR_TRAP
} ArchMLMIRTermKind;
typedef struct {
    ArchMLMIRTermKind kind;
    ArchMLValue value;
    ArchMLMIREdge yes, no;
} ArchMLMIRTerm;
typedef struct {
    const ArchMLValue *params;
    size_t param_count;
    const ArchMLMIRInst *insts;
    size_t inst_count;
    ArchMLMIRTerm term;
} ArchMLMIRBlock;
typedef struct {
    uint32_t size, alignment;
} ArchMLMIRLocal;
typedef struct {
    const char *name;
    ArchMLMIRType result;
    const ArchMLMIRType *types;
    size_t value_count, param_count; /* Values [0, param_count) are ABI parameters. */
    const ArchMLMIRBlock *blocks;
    size_t block_count;
    const ArchMLMIRLocal *locals;
    size_t local_count;
} ArchMLMIRFunction;
typedef struct {
    const char *name;
    ArchMLMIRType result;
    const ArchMLMIRType *params;
    size_t param_count;
} ArchMLMIRImport;
typedef struct {
    const char *name;
    const uint64_t *words; /* NULL means zero initialization (or external). */
    size_t word_count;    /* Zero declares an external data symbol. */
} ArchMLMIRGlobal;
typedef struct {
    unsigned version; /* ARCHML_MIR_SCHEMA_VERSION. */
    const ArchMLMIRFunction *functions;
    size_t function_count;
    const ArchMLMIRImport *imports;
    size_t import_count;
    const ArchMLMIRGlobal *globals;
    size_t global_count;
} ArchMLMIRModule;

typedef enum {
    ARCHML_BACKEND_OK = 0, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_UNSUPPORTED,
    ARCHML_BACKEND_LIMIT, ARCHML_BACKEND_NOMEM, ARCHML_BACKEND_CANCELLED,
    ARCHML_BACKEND_INTERNAL
} ArchMLBackendStatus;
typedef enum {
    ARCHML_BACKEND_INPUT = 0, ARCHML_BACKEND_VERIFY, ARCHML_BACKEND_SELECT,
    ARCHML_BACKEND_ALLOCATE, ARCHML_BACKEND_EMIT, ARCHML_BACKEND_SCHEDULE
} ArchMLBackendStage;
enum {
    ARCHML_BACKEND_SCHEDULE_PURE = 1u,
    ARCHML_BACKEND_PHYSICAL_RECORDS = 2u,
    ARCHML_BACKEND_MACHINE_CODE = 4u,
    /* Assembly-only: use GAS PIC address materialization. */
    ARCHML_BACKEND_PIC = 8u
};
typedef struct {
    ArchMLBackendStatus status;
    ArchMLBackendStage stage;
    size_t function, block, instruction; /* SIZE_MAX if unavailable. */
    char message[192];
} ArchMLBackendDiagnostic;
typedef struct {
    size_t max_output_bytes; /* 0 selects the default. */
    int (*cancelled)(void *user);
    void *user;
} ArchMLBackendOptions;
typedef struct {
    char *data;
    size_t size;
} ArchMLBackendArtifact;

/* Borrowed immutable input/options for this call. Output is owned by the caller
 * and must be empty on entry; on failure no artifact is published. */
ArchMLBackendStatus archml_backend_compile(const ArchMLMIRModule *module,
    const ArchMLBackendOptions *options, ArchMLBackendArtifact *artifact,
    ArchMLBackendDiagnostic *diagnostic);
/* Flags zero selects the existing non-PIC assembly. Output modes are mutually
 * exclusive. PIC is valid only for assembly output.
 * MACHINE_CODE returns raw position-independent instruction bytes for the
 * generated RV64I or RV64IM target, for one function (entry at byte zero, no
 * imports or globals). Use size, not strlen; the library does not execute it. */
ArchMLBackendStatus archml_backend_compile_ex(const ArchMLMIRModule *module,
    const ArchMLBackendOptions *options, unsigned flags, ArchMLBackendArtifact *artifact,
    ArchMLBackendDiagnostic *diagnostic);
ArchMLBackendStatus archml_backend_compile_physical(const ArchMLMIRModule *module,
    const ArchMLBackendOptions *options, ArchMLBackendArtifact *artifact,
    ArchMLBackendDiagnostic *diagnostic);
/* Decode a length-delimited canonical text stream as data, not as C source. */
ArchMLBackendStatus archml_backend_compile_text(const char *text, size_t size,
    const ArchMLBackendOptions *options, ArchMLBackendArtifact *artifact,
    ArchMLBackendDiagnostic *diagnostic);
ArchMLBackendStatus archml_backend_compile_text_ex(const char *text, size_t size,
    const ArchMLBackendOptions *options, unsigned flags, ArchMLBackendArtifact *artifact,
    ArchMLBackendDiagnostic *diagnostic);
/* Optional, per-compilation hints for the exact input, in verified source MIR
 * coordinates. The scheduler may prefer a nonzero answer between independent
 * instructions of equal local depth. Hints cannot add or remove dependencies
 * or move an instruction across an effect barrier. A callback is borrowed,
 * invoked synchronously, and must not mutate the input or throw across C. */
typedef struct {
    int (*prefer)(const void *user, size_t function, size_t block, ArchMLValue dst);
    const void *user;
} ArchMLBackendScheduleHints;
/* Hints are consumed only with ARCHML_BACKEND_SCHEDULE_PURE on supporting
 * providers. The existing entry points and options ABI are unchanged. */
ArchMLBackendStatus archml_backend_compile_text_with_schedule_hints(const char *text, size_t size,
    const ArchMLBackendOptions *options, unsigned flags, const ArchMLBackendScheduleHints *hints,
    ArchMLBackendArtifact *artifact, ArchMLBackendDiagnostic *diagnostic);

typedef enum {
    ARCHML_BACKEND_FACT_OBSERVABLE_INPUT = 1, /* key: function-local SSA value */
    ARCHML_BACKEND_FACT_CONTROL_EDGE,        /* block: source; key: destination block */
    ARCHML_BACKEND_FACT_RETURN_VALUE,       /* block: return block; key: returned SSA value */
} ArchMLBackendFactKind;

/* Optional hints for the exact text submitted to the compiler. Coordinates
 * are zero-based source MIR ordinals; block is SIZE_MAX for function-level
 * queries. A positive answer is not proof: consumers must check applicability
 * independently. Callbacks are synchronous, borrowed, and must not mutate the
 * input or throw across C. NULL preserves the existing compile path. */
typedef struct {
    int (*contains)(const void *user, ArchMLBackendFactKind kind, size_t function,
        size_t block, uint32_t key);
    /* Candidate masks for a function-local i64 SSA value. Unknown bits are
     * clear in both masks; consumers must independently confirm masks used. */
    int (*known_bits)(const void *user, size_t function, ArchMLValue value,
        uint64_t *zero, uint64_t *one);
    const void *user;
} ArchMLBackendFactHints;

ArchMLBackendStatus archml_backend_compile_text_with_facts(const char *text, size_t size,
    const ArchMLBackendOptions *options, unsigned flags, const ArchMLBackendFactHints *facts,
    ArchMLBackendArtifact *artifact, ArchMLBackendDiagnostic *diagnostic);
void archml_backend_artifact_destroy(ArchMLBackendArtifact *artifact);
const char *archml_backend_target(void);

#ifdef __cplusplus
}
#endif
#endif
