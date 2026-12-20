#ifndef SYSML_H
#define SYSML_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* Lifetime contract: initialize Arena with {0}. Every AST node, list, copied
 * name, decoded string, and diagnostic belongs to its supplied arena. Never
 * free individual nodes. arena_reset/free invalidate ALL such pointers.
 * Source is a NUL-terminated byte string (no embedded source NUL).
 * Source bytes are borrowed by Lexer/Parser until parsing finishes; AST names
 * and strings are copied. Spans use zero-based half-open byte offsets and
 * one-based byte line/column coordinates (tabs count as one byte).
 * Allocation failure/size overflow is fatal; source errors are diagnostics.
 * The frontend is reentrant and has no mutable global state. */
typedef struct ArenaBlock ArenaBlock;
typedef struct Arena { ArenaBlock *head; } Arena;
void *xmalloc(size_t size);
void *xrealloc(void *ptr, size_t size);
void *arena_alloc(Arena *arena, size_t size);
char *arena_strndup(Arena *arena, const char *s, size_t n);
void arena_reset(Arena *arena);
void arena_free(Arena *arena);
typedef struct Span { size_t start, end; unsigned line, column; } Span;
typedef struct Diagnostic {
    Span span;
    const char *message;
    struct Diagnostic *next;
} Diagnostic;
typedef struct Diagnostics {
    Arena *arena;
    Diagnostic *head, *tail;
    size_t count;
} Diagnostics;
void diagnostics_init(Diagnostics *d, Arena *arena);
void diagnostic_add(Diagnostics *d, Span span, const char *fmt, ...);
void diagnostics_print(const Diagnostics *d, FILE *out, const char *filename);

typedef enum TokenKind {
    TOK_EOF, TOK_ERROR, TOK_IDENT, TOK_INT, TOK_STRING,
    TOK_TYPE, TOK_EXTERN, TOK_FN, TOK_LET, TOK_IF, TOK_THEN, TOK_ELSE,
    TOK_TRUE, TOK_FALSE, TOK_MATCH, TOK_WITH, TOK_END, TOK_WHILE, TOK_DO,
    TOK_LPAREN, TOK_RPAREN, TOK_LBRACE, TOK_RBRACE, TOK_COMMA, TOK_COLON,
    TOK_SEMI, TOK_DOT, TOK_PIPE, TOK_ARROW, TOK_FATARROW, TOK_EQ,
    TOK_PLUS, TOK_MINUS, TOK_STAR, TOK_SLASH, TOK_PERCENT, TOK_BANG,
    TOK_EQEQ, TOK_NE, TOK_LT, TOK_LE, TOK_GT, TOK_GE, TOK_AND, TOK_OR
} TokenKind;
typedef struct Token {
    TokenKind kind;
    Span span;
    const char *text; /* borrowed raw source slice; NOT NUL terminated */
    size_t length;
    uint64_t magnitude; /* allows 2^63, accepted only under unary minus */
    const char *string; /* arena-owned decoded bytes for TOK_STRING */
    size_t string_length; /* strings may contain embedded NUL */
} Token;
typedef struct Lexer {
    const char *source;
    size_t length, pos;
    unsigned line, column;
    Arena *arena;
    Diagnostics *diagnostics;
} Lexer;
/* ASCII identifiers; decimal/0x integers; nonnested block comments.
 * Minus is always its own token. Strings support \\, \", \n, \r, \t,
 * \0 and \xHH. Raw newline in a string is rejected. CRLF is one newline.
 * '.' is tokenized but qualified expressions are reserved, not accepted.
 * Copying Lexer permits lookahead (speculative lexing may add diagnostics).
 * lexer_next returns TOK_ERROR after diagnosing, and always makes progress. */
void lexer_init(Lexer *l, const char *source, Arena *arena, Diagnostics *d);
Token lexer_next(Lexer *l);
const char *token_kind_name(TokenKind kind);

/* TypeSyntax is syntax, not a unification type. NULL annotation means infer.
 * Surface type extension: (A, B) is a tuple, (A, B) -> C a function type;
 * A -> B is a one-argument function type. Arrows associate to the right. */
typedef enum TypeSyntaxKind { TS_NAME, TS_TUPLE, TS_FUNCTION } TypeSyntaxKind;
typedef struct TypeSyntax TypeSyntax;
struct TypeSyntax {
    TypeSyntaxKind kind;
    Span span;
    const char *name;
    TypeSyntax **items;
    size_t count;
    TypeSyntax *result;
};
typedef struct Param { const char *name; TypeSyntax *annotation; Span span; } Param;
typedef struct Expr Expr;
typedef struct MatchArm {
    const char *constructor;
    const char **bindings; /* constructor-only patterns; no nested patterns */
    size_t count;
    Expr *body;
    Span span;
} MatchArm;
typedef enum ExprKind {
    EX_INT, EX_BOOL, EX_UNIT, EX_STRING, EX_VAR, EX_UNARY, EX_BINARY,
    EX_LET, EX_BLOCK, EX_IF, EX_FN, EX_CALL, EX_TUPLE, EX_MATCH, EX_WHILE
} ExprKind;
struct Type; /* W2 can attach inferred types without replacing syntax. */
struct Expr {
    ExprKind kind;
    Span span;
    struct Type *type; /* initially NULL; owned by the checker */
    union {
        int64_t integer;
        bool boolean;
        struct { const char *data; size_t length; } string;
        const char *name; /* variables AND constructor names: checker resolves */
        struct { TokenKind op; Expr *operand; } unary;
        struct { TokenKind op; Expr *left, *right; } binary;
        struct { const char *name; TypeSyntax *annotation; Expr *value, *body; } let;
        struct { Expr **items; size_t count; } list; /* EX_BLOCK / EX_TUPLE */
        struct { Expr *condition, *then_branch, *else_branch; } conditional;
        struct { Param *params; size_t count; TypeSyntax *result; Expr *body; } fn;
        struct { Expr *callee; Expr **args; size_t count; } call;
        struct { Expr *subject; MatchArm *arms; size_t count; } match;
        struct { Expr *condition, *body; } loop;
    } as;
};
typedef struct Variant {
    const char *name;
    TypeSyntax **fields;
    size_t count;
    Span span;
} Variant;
typedef enum DeclKind { DECL_TYPE, DECL_EXTERN, DECL_FN } DeclKind;
typedef struct Decl {
    DeclKind kind;
    Span span;
    const char *name;
    Param *params;
    size_t param_count;
    TypeSyntax *result;
    Expr *body;
    Variant *variants;
    size_t variant_count;
    struct Decl *next;
} Decl;
typedef struct Program { Decl *decls; size_t count; } Program;
Expr *expr_new(Arena *arena, ExprKind kind, Span span);
Decl *decl_new(Arena *arena, DeclKind kind, Span span, const char *name);
void ast_dump_expr(FILE *out, const Expr *expr);
void ast_dump_program(FILE *out, const Program *program);
typedef struct Parser {
    Lexer lexer;
    Token current, previous;
    Arena *arena;
    Diagnostics *diagnostics;
    unsigned depth;
} Parser;
void parser_init(Parser *p, const char *source, Arena *arena, Diagnostics *d);
/* Returns a partial, arena-owned tree even on errors. Callers MUST reject
 * diagnostics.count != 0 before typechecking/executing. Recovery synchronizes
 * at declarations; malformed expression nodes may be EX_UNIT placeholders.
 * Blocks are sequential; a trailing ';' appends unit. A block-local let binds
 * the remaining block, represented as EX_LET(value, body). No mutable locals.
 * Parser nesting (including sequential block continuations) is capped at
 * 256 to diagnose hostile input safely. while accepts an expression body
 * as a superset of the contract's braced body. */
Program *parser_parse(Parser *p);
Program *parse_program(Arena *arena, Diagnostics *d, const char *source);
#endif
