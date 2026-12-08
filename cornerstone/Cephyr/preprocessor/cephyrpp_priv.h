#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
/*
 * cephyrpp_priv.h — CephyrPP Internal Types and Definitions
 * ===================================================
 *
 * Defines the token type enum, data structures for the lexer state,
 * macro storage (with hide-set nest counter), and internal constants.
 *
 * Token design follows ucpp's model: tokens are classified into
 * whitespace, identifiers, literals, operators, and preprocessor-
 * specific tokens.  The token enum order is semantically meaningful
 * and must be kept in sync with cephyrpp_token_name().
 */

#ifndef CEPHYRPP_PRIV_H
#define CEPHYRPP_PRIV_H

#include "cephyrpp.h"
#include <stddef.h>
#include <setjmp.h>

/* ── token types ──────────────────────────────────────────────────── */

/*
 * Token type enum.  NONE must be 0.  The ordering is important for
 * the STRING_TOKEN() macro and the operator name table.
 */
enum {
    /* whitespace / sentinel */
    NONE = 0,          /* whitespace between tokens */
    NEWLINE,           /* end of logical line */
    COMMENT,           /* block or line comment */

    /* literals */
    NUMBER,            /* integer or floating constant */
    NAME,              /* identifier (also used for keywords) */
    STRING,            /* string literal "..." */
    CHAR,              /* character literal '...' */

    /* punctuation — single-character operators */
    SLASH,             /* /  */
    ASSLASH,           /* /= */
    MINUS,             /* -  */
    MMINUS,            /* -- */
    ASMINUS,           /* -= */
    ARROW,             /* -> */
    PLUS,              /* +  */
    PPLUS,             /* ++ */
    ASPLUS,            /* += */
    LT,                /* <  */
    LEQ,               /* <= */
    LSH,               /* << */
    ASLSH,             /* <<= */
    GT,                /* >  */
    GEQ,               /* >= */
    RSH,               /* >> */
    ASRSH,             /* >>= */
    ASGN,              /* =  */
    SAME,              /* == */
    NOT,               /* ~  */
    NEQ,               /* != */
    AND,               /* &  */
    LAND,              /* && */
    ASAND,             /* &= */
    OR,                /* |  */
    LOR,               /* || */
    ASOR,              /* |= */
    PCT,               /* %  */
    ASPCT,             /* %= */
    STAR,              /* *  */
    ASSTAR,            /* *= */
    CIRC,              /* ^  */
    ASCIRC,            /* ^= */
    LNOT,              /* !  */
    LBRA,              /* {  */
    RBRA,              /* }  */
    LBRK,              /* [  */
    RBRK,              /* ]  */
    LPAR,              /* (  */
    RPAR,              /* )  */
    COMMA,             /* ,  */
    QUEST,             /* ?  */
    SEMIC,             /* ;  */
    COLON,             /* :  */
    DOT,               /* .  */
    MDOTS,             /* ... */
    SHARP,             /* #  */
    DSHARP,            /* ## */

    /* digraphs (C95) */
    DIG_LBRK,          /* <:  */
    DIG_RBRK,          /* :>  */
    DIG_LBRA,          /* <%  */
    DIG_RBRA,          /* %>  */
    DIG_SHARP,         /* %:  */
    DIG_DSHARP,        /* %:%: */

    /* preprocessor-specific */
    OPT_NONE,          /* optional space for output formatting */
    MACROARG,          /* placeholder for a macro argument */
    PRAGMA,            /* a #pragma token */
    CONTEXT,           /* new file / #line marker */

    /*
     * The token value for "unary +" and "unary -" in expression
     * evaluation.  These are synthetic and must be above the
     * LAST_MEANINGFUL_TOKEN threshold.
     */
    LAST_MEANINGFUL_TOKEN = 512,

    UPLUS = 512,       /* unary + */
    UMINUS,            /* unary - */
};

/* ── token helpers ────────────────────────────────────────────────── */

/*
 * STRING_TOKEN(t) — true if token type t carries a `name` string.
 * Whitespace is excluded unless SEMPER_FIDELIS is defined.
 */
#define STRING_TOKEN(t) \
    ((t) >= NUMBER && (t) <= CHAR)

/*
 * ttMWS(t) — true if token is macro whitespace (space, comment, opt_none).
 */
#define ttMWS(t) \
    ((t) == NONE || (t) == COMMENT || (t) == OPT_NONE)

/*
 * ttWHI(t) — true if token is any whitespace (MWS or newline).
 */
#define ttWHI(t) \
    (ttMWS(t) || (t) == NEWLINE)

/* ── token data ───────────────────────────────────────────────────── */

typedef struct {
    int    type;        /* token type from enum above */
    long   line;        /* source line number */
    char  *name;        /* text content (for STRING_TOKEN types) */
} cephyrpp_token_t;

/* ── token FIFO (dynamic array) ───────────────────────────────────── */

typedef struct {
    cephyrpp_token_t *t;   /* token array */
    size_t         nt;  /* number of tokens */
    size_t         art; /* allocation-rounded total */
    size_t         pos; /* next input token while rescanning */
} cephyrpp_token_fifo_t;

/* ── macro definition ──────────────────────────────────────────────── */

/*
 * Macro storage.  The `nest` field is the core of the hide-set
 * mechanism.  When a macro is being expanded, its `nest` is
 * incremented.  During substitution, if m->nest > reject_nested,
 * the identifier is emitted as a plain token — this prevents
 * infinite recursion per the ISO C standard.
 *
 * A macro with narg == -1 is an object-like macro.
 */
typedef struct cephyrpp_macro_s {
    char              *name;          /* macro identifier */
    int                narg;          /* number of parameters (-1 = object-like) */
    char             **arg;           /* parameter names (NULL for object-like) */
    int                vaarg;         /* 1 if variadic (... / __VA_ARGS__) */
    int                nest;          /* hide-set: current expansion depth */
    cephyrpp_token_fifo_t val;           /* replacement token list */
} cephyrpp_macro_t;

/* ── hash table entry (maps name → macro) ──────────────────────────── */

/*
 * A hash table entry stored in the macro table.  The `hash` field
 * is precomputed with XXH64 for fast comparison before strcmp.
 */
typedef struct cephyrpp_hash_entry_s {
    struct cephyrpp_hash_entry_s *next;  /* chain for collision resolution */
    uint64_t  hash;                   /* XXH64 of the key */
    char     *key;                    /* string key (owned) */
    cephyrpp_macro_t *macro;             /* the macro value (owned) */
} cephyrpp_hash_entry_t;

/* ── hash table ───────────────────────────────────────────────────── */

typedef struct cephyrpp_hash_s {
    cephyrpp_hash_entry_t **buckets;
    size_t               nbuckets;
    size_t               count;
    uint64_t             seed;        /* XXH64 seed for hash diversification */
} cephyrpp_hash_t;

/* ── lexer state ──────────────────────────────────────────────────── */

/*
 * Flags for the lexer / preprocessor state.
 */
enum {
    CEPHYRPP_F_DISCARD_COMMENTS   = 1 << 0,
    CEPHYRPP_F_CPLUSPLUS_COMMENTS = 1 << 1,
    CEPHYRPP_F_HANDLE_TRIGRAPHS   = 1 << 2,
    CEPHYRPP_F_MACRO_VAARG        = 1 << 3,
    CEPHYRPP_F_LINE_NUM           = 1 << 4,
    CEPHYRPP_F_TEXT_OUTPUT        = 1 << 5,
    CEPHYRPP_F_KEEP_OUTPUT        = 1 << 6,
    CEPHYRPP_F_LEXER              = 1 << 7,   /* lexer-only mode (no macro expansion) */
    CEPHYRPP_F_READ_AGAIN         = 1 << 8,   /* re-emit last token */
    CEPHYRPP_F_WARN_STANDARD      = 1 << 9,
    CEPHYRPP_F_FAIL_SHARP         = 1 << 10,
    CEPHYRPP_F_HANDLE_PRAGMA      = 1 << 11,
};

/*
 * Lexer state.  Encapsulates the input source, output destination,
 * current token, and configuration flags.
 */
typedef struct cephyrpp_lexer_state_s {
    /* input */
    FILE          *input;
    char          *input_buf;
    size_t         ebuf;          /* bytes in input_buf */
    size_t         pbuf;          /* read position in input_buf */
    int            lka[2];        /* lookahead characters */
    int            nlka;          /* number of lookahead chars */
    char          *input_string;  /* for string-based input */
    int            from_string;   /* 1 if reading from input_string */

    /* output */
    FILE          *output;
    cephyrpp_token_fifo_t *output_fifo;   /* current token output FIFO */
    cephyrpp_token_fifo_t *toplevel_of;   /* top-level output FIFO */

    /* current token */
    cephyrpp_token_t *ctok;          /* current token */
    int            pending_token; /* 1 if a token is pending */
    int            lex_error;
    int            line_changed;

    /* state */
    long           line;          /* current line number */
    long           oline;         /* previous line number */
    unsigned long  flags;         /* CEPHYRPP_F_* flags */
    int            ifnest;        /* #if nesting depth */
    int            condnest;      /* conditional inclusion nesting */
    int            condcomp;      /* 1 if we should skip text */
    int            condmet;       /* 1 if a true branch was seen */
    unsigned long  condf[2];      /* conditional state stack */

    /* garbage collection for temporary strings */
    struct {
        char **garbage;
        size_t ngarb;
        size_t memgarb;
    } gf;

    /* include stack */
    char         **inc_names;
    long          *inc_lines;
    size_t         inc_depth;
    size_t         inc_mem;
    const char   **include_paths;
    size_t         include_count;
    size_t         include_depth;
    char         **once_names;
    size_t         once_count;
    size_t         once_mem;
    char          *source_name;
    const char    *input_name;
} cephyrpp_lexer_state_t;

/* ── default flags per language ───────────────────────────────────── */

#define CEPHYRPP_F_DEFAULT_PREPROCESSOR \
    (CEPHYRPP_F_DISCARD_COMMENTS   | \
     CEPHYRPP_F_WARN_STANDARD      | \
     CEPHYRPP_F_FAIL_SHARP         | \
     CEPHYRPP_F_MACRO_VAARG        | \
     CEPHYRPP_F_CPLUSPLUS_COMMENTS | \
     CEPHYRPP_F_LINE_NUM           | \
     CEPHYRPP_F_TEXT_OUTPUT        | \
     CEPHYRPP_F_KEEP_OUTPUT        | \
     CEPHYRPP_F_HANDLE_TRIGRAPHS)

/* ── internal constants ────────────────────────────────────────────── */

#define CEPHYRPP_TOK_MEMG   32    /* token list allocation granularity */
#define CEPHYRPP_INPUT_BUF  8192  /* input buffer size */
#define CEPHYRPP_HASH_SEED  0x9e3779b97f4a7c15ULL  /* default XXH64 seed */

/* ── internal function declarations ────────────────────────────────── */

#ifdef __cplusplus
extern "C" {
#endif

/* lexer */
void cephyrpp_lexer_init(cephyrpp_lexer_state_t *ls, FILE *input, FILE *output,
                      unsigned long flags);
void cephyrpp_lexer_init_string(cephyrpp_lexer_state_t *ls, const char *source,
                             FILE *output, unsigned long flags);
void cephyrpp_lexer_free(cephyrpp_lexer_state_t *ls);
int  cephyrpp_next_token(cephyrpp_lexer_state_t *ls);
void cephyrpp_print_token(cephyrpp_lexer_state_t *ls, cephyrpp_token_t *tok, long line);
void cephyrpp_print_space(cephyrpp_lexer_state_t *ls);
const char *cephyrpp_token_name(cephyrpp_token_t *tok);
char *cephyrpp_quote_filename(const char *name);

/* hash table */
cephyrpp_hash_t *cephyrpp_hash_create(size_t nbuckets, uint64_t seed);
void          cephyrpp_hash_destroy(cephyrpp_hash_t *ht);
cephyrpp_macro_t *cephyrpp_hash_get(cephyrpp_hash_t *ht, const char *key);
int           cephyrpp_hash_put(cephyrpp_hash_t *ht, const char *key, cephyrpp_macro_t *macro);
int           cephyrpp_hash_del(cephyrpp_hash_t *ht, const char *key);

/* macro */
void cephyrpp_macro_init(cephyrpp_hash_t *ht);
void cephyrpp_macro_wipe(cephyrpp_hash_t *ht);
int  cephyrpp_handle_define(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht);
int  cephyrpp_handle_undef(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht);
int  cephyrpp_substitute_macro(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht,
                            cephyrpp_macro_t *m, cephyrpp_token_fifo_t *tfi,
                            int penury, int reject_nested, long l);
cephyrpp_macro_t *cephyrpp_macro_get(cephyrpp_hash_t *ht, const char *name);

/* eval */
long cephyrpp_eval_expr(cephyrpp_token_fifo_t *tf, cephyrpp_hash_t *ht,
                     int *error, int preprocess);

/* gc */
void cephyrpp_throw_away(cephyrpp_lexer_state_t *ls, char *s);
void cephyrpp_garbage_collect(cephyrpp_lexer_state_t *ls);


/* ── shared helpers across compilation units ───────────────────────── */

/* token FIFO */
void cephyrpp_fifo_add(cephyrpp_token_fifo_t *f, cephyrpp_token_t tok);
void cephyrpp_fifo_free_contents(cephyrpp_token_fifo_t *f);

/* macro allocation */
cephyrpp_macro_t *cephyrpp_macro_new_object(void);
cephyrpp_macro_t *cephyrpp_macro_new_function(int narg, int vaarg);
void cephyrpp_macro_free(cephyrpp_macro_t *m);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
extern "C" {
#endif
/* ── plugin manager ───────────────────────────────────────────────── */

int  cephyrpp_plugin_load_dir(const char *dir_path);
void cephyrpp_plugin_unload_all(void);
int  cephyrpp_plugin_begin(void);
void cephyrpp_plugin_end(void);
int  cephyrpp_plugin_dispatch_directive(cephyrpp_lexer_state_t *ls,
                                     cephyrpp_hash_t *ht,
                                     const char *directive_name);
int  cephyrpp_plugin_dispatch_pragma(cephyrpp_lexer_state_t *ls,
                                  cephyrpp_hash_t *ht,
                                  const char *pragma_name);
int  cephyrpp_plugin_dispatch_include(cephyrpp_lexer_state_t *ls,
                                   cephyrpp_hash_t *ht,
                                   const char *path,
                                   int angled);
int  cephyrpp_plugin_has_directive(const char *directive_name);
int  cephyrpp_plugin_mark_once(cephyrpp_lexer_state_t *ls);

#ifdef __cplusplus
}
#endif

#endif /* CEPHYRPP_PRIV_H */
