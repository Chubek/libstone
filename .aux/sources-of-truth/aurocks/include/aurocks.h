/*
 * aurocks.h -- shared declarations for the Aurocks parser generator.
 *
 * Aurocks reads a scannerless context-free grammar, builds an LR(0)
 * automaton with SLR(1) lookahead sets, and emits a language-neutral
 * m4 data file.  A profile turns that data into a GLR parser.
 */
#ifndef AUROCKS_H
#define AUROCKS_H

#include <stddef.h>
#include <stdio.h>

/* ---------------------------------------------------------------- */
/* Small growable buffers                                            */
/* ---------------------------------------------------------------- */

typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} Str;

typedef struct {
    int   *data;
    size_t len;
    size_t cap;
} IntVec;

void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t size);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
void  die(const char *fmt, ...);

void str_init(Str *s);
void str_free(Str *s);
void str_push(Str *s, char c);
void str_append(Str *s, const char *p, size_t n);
void str_append_cstr(Str *s, const char *p);
char *str_take(Str *s);

void intvec_init(IntVec *v);
void intvec_free(IntVec *v);
void intvec_push(IntVec *v, int x);
int  intvec_contains(const IntVec *v, int x);
void intvec_sort(IntVec *v);

/* ---------------------------------------------------------------- */
/* Grammar                                                           */
/* ---------------------------------------------------------------- */

typedef struct {
    char *name;      /* terminal name, or $ignoreN for layout patterns */
    Str   pattern;   /* regular expression source */
    int   ignore;    /* consumed between grammar terminals */
    int   literal;   /* quoted literal, useful for diagnostics */
} Terminal;

typedef struct {
    int    lhs;      /* nonterminal id */
    IntVec rhs;      /* terminal id, or nterms + nonterminal id */
} Rule;

typedef struct {
    char     *name;
    Terminal *terms;
    int       nterms, capterms;
    char    **nts;
    int       nnts, capnts;
    Rule     *rules;
    int       nrules, caprules;
    int       start_nt;
    int       start_rule;   /* augmented rule number, always 0 */
    int       max_rhs;
} Grammar;

Grammar *grammar_parse(const char *path);
void     grammar_free(Grammar *g);
void     grammar_add_terminal(Grammar *g, const char *name,
                              const char *pattern, size_t len,
                              int ignore, int literal);
int      grammar_find_terminal(const Grammar *g, const char *name);
int      grammar_find_nt(const Grammar *g, const char *name);
int      grammar_add_nt(Grammar *g, const char *name);
void     grammar_add_rule(Grammar *g, int lhs, IntVec *rhs);
void     grammar_validate(Grammar *g);
void     grammar_dump(const Grammar *g, FILE *out);

/* ---------------------------------------------------------------- */
/* Regular expressions and DFAs                                      */
/* ---------------------------------------------------------------- */

typedef struct {
    int accept;
    int edge_start;
    int edge_count;
} DfaState;

typedef struct {
    int start;
    int nstates;
} TermDfa;

typedef struct {
    DfaState *states;
    int       nstates, capstates;
    int      *edge_byte;
    int      *edge_next;
    int       nedges, capedges;
    TermDfa  *term_dfa;
    int       nterm_dfa, capterm_dfa;
} DfaSet;

DfaSet *dfa_new(void);
void    dfa_free(DfaSet *d);
int     dfa_add_terminal(DfaSet *d, const char *pattern, size_t len,
                         char *err, size_t errlen);
int     dfa_match_longest(const DfaSet *d, int term,
                          const unsigned char *input, size_t len, size_t pos);

/* ---------------------------------------------------------------- */
/* LR tables                                                         */
/* ---------------------------------------------------------------- */

typedef struct {
    int  nstates;
    int  nterms;
    int  nnts;
    int *action_off;    /* nstates * (nterms + 1) + 1 */
    int *action_count;  /* nstates * (nterms + 1)     */
    int *action_data;   /* pairs: kind, argument      */
    int  nactions;
    int *go;            /* nstates * nnts, state or -1 */
    int  accept_state;
    int  conflicts;
    int  max_rhs;
} LrTables;

LrTables *lr_build(Grammar *g, int verbose);
void      lr_free(LrTables *t);
const char *lr_action_name(int kind);

/* ---------------------------------------------------------------- */
/* Emission and driver                                               */
/* ---------------------------------------------------------------- */

int emit_m4(const Grammar *g, const LrTables *t, const DfaSet *d, FILE *out);
int run_m4(const char *profile, const char *profile_dir,
           const char *m4_path, const char *out_path);

#endif /* AUROCKS_H */
