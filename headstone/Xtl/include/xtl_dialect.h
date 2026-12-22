#ifndef XTL_DIALECT_H
#define XTL_DIALECT_H

#include "xtl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { XTL_DIALECT_EBNF = 1 } Xtl_DialectType;

typedef struct XtlDialect {
    const char *Grammar;
    const char *Summary;
    Xtl_DialectType Type;
} Xtl_Dialect;

typedef struct Xtl_DialectGrammar Xtl_DialectGrammar;
typedef struct Xtl_DialectTree Xtl_DialectTree;

typedef struct {
    const char *name;
    size_t begin, end, next;
} Xtl_DialectCapture;

/* XTL_DIALECT_EBNF descriptors use Tria PEG syntax (e.g. "number = [0-9]+;").
 * Rules use = or <- and end in a semicolon. Choices are ordered, input
 * whitespace is explicit, and the first rule is the start rule. Validation
 * and parsing consume all length bytes and reject embedded NUL bytes.
 * Errors go to the interpreter result; compile and parse set *out to NULL on
 * failure. A compiled grammar does not borrow the descriptor. */
int Xtl_DialectCompile(Xtl_Interp *interp, const Xtl_Dialect *dialect,
                       Xtl_DialectGrammar **out);
int Xtl_DialectValidate(Xtl_Interp *interp, const Xtl_DialectGrammar *grammar,
                        const char *source, size_t length);
void Xtl_DialectGrammarFree(Xtl_DialectGrammar *grammar);

int Xtl_DialectParse(Xtl_Interp *interp, const Xtl_DialectGrammar *grammar,
                     const char *source, size_t length, Xtl_DialectTree **out);
void Xtl_DialectTreeFree(Xtl_DialectTree *tree);

/* The tree owns its captures and names and can outlive the grammar and
 * source. Captures are in preorder; next is the index after the subtree,
 * and [begin, end) is a byte range in the original source. name is borrowed
 * until the tree is freed. CaptureAt returns XTL_ERROR for an invalid index. */
size_t Xtl_DialectCaptureCount(const Xtl_DialectTree *tree);
int Xtl_DialectCaptureAt(const Xtl_DialectTree *tree, size_t index,
                         Xtl_DialectCapture *out);

typedef struct Xtl_DialectRegistry Xtl_DialectRegistry;

/* Registries are independent of interpreters. Synchronize shared access
 * externally. Create returns NULL if allocation fails. */
Xtl_DialectRegistry *Xtl_DialectRegistryCreate(void);
void Xtl_DialectRegistryFree(Xtl_DialectRegistry *registry);

/* Register copies the descriptor and compiles its grammar before publishing
 * it. Names are nonempty, case-sensitive C strings. Duplicate names fail. */
int Xtl_DialectRegistryRegister(Xtl_Interp *interp, Xtl_DialectRegistry *registry,
                                const char *name, const Xtl_Dialect *dialect);

/* Returned descriptor and grammar are borrowed until unregister or free.
 * grammarOut is optional and receives NULL if the name is absent. */
const Xtl_Dialect *Xtl_DialectRegistryLookup(const Xtl_DialectRegistry *registry,
                                            const char *name,
                                            const Xtl_DialectGrammar **grammarOut);
int Xtl_DialectRegistryUnregister(Xtl_Interp *interp, Xtl_DialectRegistry *registry,
                                  const char *name);

/* The descriptor format is a three-element Tcl list: ebnf, summary, grammar.
 * Parsing does not evaluate Tcl code or compile the grammar. Both functions
 * set *out to NULL on error. Release a successful serialization with
 * Xtl_DecrRefCount and a successful deserialization with Xtl_DialectFree. */
int Xtl_DialectSerialize(Xtl_Interp *interp, const Xtl_Dialect *dialect,
                         Xtl_Obj **out);
int Xtl_DialectDeserialize(Xtl_Interp *interp, Xtl_Obj *obj, Xtl_Dialect **out);
void Xtl_DialectFree(Xtl_Dialect *dialect);

/* Read a descriptor in the format above, then register it atomically under
 * name. An open, read, parse or compilation failure leaves the registry intact. */
int Xtl_DialectRegistryLoadFile(Xtl_Interp *interp, Xtl_DialectRegistry *registry,
                                const char *name, const char *path);

#ifdef __cplusplus
}
#endif

#endif
