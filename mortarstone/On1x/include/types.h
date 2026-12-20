#ifndef SYSML_TYPES_H
#define SYSML_TYPES_H
#include "sysml.h"

typedef enum TypeKind {
    TY_VAR, TY_INT, TY_BOOL, TY_UNIT, TY_STRING, TY_PTR,
    TY_FUNCTION, TY_TUPLE, TY_NAMED
} TypeKind;
typedef struct Type {
    TypeKind kind;
    unsigned level;             /* UINT_MAX denotes a quantified variable. */
    size_t id;
    struct Type *link;
    const char *name;
    struct Type **items;
    size_t count;
    struct Type *result;
} Type;
typedef struct Types { Arena *arena; size_t next_id; } Types;
typedef enum UnifyResult { UNIFY_OK, UNIFY_MISMATCH, UNIFY_OCCURS } UnifyResult;

Type *type_new(Types *types, TypeKind kind);
Type *type_variable(Types *types, unsigned level);
Type *type_function(Types *types, Type **params, size_t count, Type *result);
Type *type_prune(Type *type);
UnifyResult type_unify(Type *left, Type *right);
void type_generalize(Type *type, unsigned level);
Type *type_instantiate(Types *types, Type *scheme, unsigned level);
/* Bounded, NUL-terminated rendering; names use checker-local variable IDs. */
void type_format(Type *type, char *buffer, size_t capacity);
#endif
