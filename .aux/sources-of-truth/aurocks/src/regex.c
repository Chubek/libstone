/* regex.c -- compile a small regular-expression dialect to a DFA.
 *
 * Supported syntax:
 *   literal bytes, ., [...] , [^...], ( ), |, * + ?, and the
 *   escapes \n \r \t \f \v \xHH \d \w \s plus escaped punctuation.
 *
 * The generated parser runs the DFA directly on source bytes.  A grammar
 * terminal therefore has no separate token buffer and no longest-match
 * rule imposed by a scanner: the GLR driver receives every accepting
 * length and decides which one the grammar can use.
 */
#include "aurocks.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- */
/* Regular-expression AST                                            */
/* ---------------------------------------------------------------- */

enum {
    R_EMPTY, R_CHAR, R_ANY, R_CLASS, R_CAT, R_ALT, R_STAR, R_PLUS, R_OPT
};

typedef struct RNode RNode;
struct RNode {
    int    kind;
    int    ch;
    unsigned char cls[32];
    RNode *a, *b;
};

typedef struct {
    const char *src;
    size_t      len, pos;
    char       *err;
    size_t      errlen;
    int         failed;
} RParser;

static void rp_error(RParser *p, const char *msg) {
    if (!p->failed) {
        snprintf(p->err, p->errlen, "%s", msg);
        p->failed = 1;
    }
}

static RNode *rnode(int kind) {
    RNode *n = xcalloc(1, sizeof *n);
    n->kind = kind;
    return n;
}

static void rfree(RNode *n) {
    if (!n) return;
    rfree(n->a);
    rfree(n->b);
    free(n);
}

static void set_add(unsigned char *cls, int c) {
    if (c >= 0 && c < 256) cls[c >> 3] |= (unsigned char)(1u << (c & 7));
}

static int set_has(const unsigned char *cls, int c) {
    return (c >= 0 && c < 256) && (cls[c >> 3] & (1u << (c & 7)));
}

static int rp_peek(RParser *p) {
    return p->pos < p->len ? (unsigned char)p->src[p->pos] : -1;
}

static int rp_get(RParser *p) {
    return p->pos < p->len ? (unsigned char)p->src[p->pos++] : -1;
}

static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Decode one escape.  kind 0 = single byte, 1 = a predefined class. */
static int rp_escape(RParser *p, unsigned char *cls) {
    int c = rp_get(p);
    switch (c) {
    case -1: rp_error(p, "trailing backslash"); return -1;
    case 'n': return '\n';
    case 'r': return '\r';
    case 't': return '\t';
    case 'f': return '\f';
    case 'v': return '\v';
    case 'x': {
        int a = hexval(rp_get(p));
        int b = hexval(rp_get(p));
        if (a < 0 || b < 0) { rp_error(p, "bad \\x escape"); return -1; }
        return (a << 4) | b;
    }
    case 'd':
        for (int i = '0'; i <= '9'; ++i) set_add(cls, i);
        return -2;
    case 'w':
        for (int i = '0'; i <= '9'; ++i) set_add(cls, i);
        for (int i = 'A'; i <= 'Z'; ++i) set_add(cls, i);
        for (int i = 'a'; i <= 'z'; ++i) set_add(cls, i);
        set_add(cls, '_');
        return -2;
    case 's':
        set_add(cls, ' '); set_add(cls, '\t'); set_add(cls, '\r');
        set_add(cls, '\n'); set_add(cls, '\f'); set_add(cls, '\v');
        return -2;
    default:
        return c;
    }
}

static RNode *rp_alt(RParser *p);

static RNode *rp_class(RParser *p) {
    RNode *n = rnode(R_CLASS);
    int negate = 0;
    if (rp_peek(p) == '^') { negate = 1; rp_get(p); }
    int first = 1;
    for (;;) {
        int c = rp_peek(p);
        if (c < 0) { rp_error(p, "unterminated character class"); rfree(n); return NULL; }
        if (c == ']' && !first) { rp_get(p); break; }
        first = 0;
        unsigned char tmp[32] = {0};
        int lo;
        if (c == '\\') {
            rp_get(p);
            int e = rp_escape(p, tmp);
            if (e == -1) { rfree(n); return NULL; }
            if (e == -2) {
                for (int i = 0; i < 32; ++i) n->cls[i] |= tmp[i];
                continue;
            }
            lo = e;
        } else {
            lo = rp_get(p);
        }
        if (rp_peek(p) == '-' && p->pos + 1 < p->len && p->src[p->pos + 1] != ']') {
            rp_get(p);
            int hi;
            int d = rp_peek(p);
            if (d == '\\') {
                rp_get(p);
                int e = rp_escape(p, tmp);
                if (e < 0) { rp_error(p, "bad range endpoint"); rfree(n); return NULL; }
                hi = e;
            } else {
                hi = rp_get(p);
            }
            if (hi < lo) { rp_error(p, "reversed character range"); rfree(n); return NULL; }
            for (int i = lo; i <= hi; ++i) set_add(n->cls, i);
        } else {
            set_add(n->cls, lo);
        }
    }
    if (negate) for (int i = 0; i < 32; ++i) n->cls[i] = (unsigned char)~n->cls[i];
    return n;
}

static RNode *rp_atom(RParser *p) {
    int c = rp_peek(p);
    if (c < 0) return rnode(R_EMPTY);
    if (c == '(') {
        rp_get(p);
        RNode *n = rp_alt(p);
        if (rp_peek(p) != ')') { rp_error(p, "expected ')'"); rfree(n); return NULL; }
        rp_get(p);
        return n;
    }
    if (c == '[') {
        rp_get(p);
        return rp_class(p);
    }
    if (c == '.') {
        rp_get(p);
        RNode *n = rnode(R_ANY);
        for (int i = 0; i < 256; ++i)
            if (i != '\n') set_add(n->cls, i);
        return n;
    }
    if (c == '\\') {
        rp_get(p);
        unsigned char tmp[32] = {0};
        int e = rp_escape(p, tmp);
        if (e == -1) return NULL;
        if (e == -2) {
            RNode *n = rnode(R_CLASS);
            memcpy(n->cls, tmp, 32);
            return n;
        }
        RNode *n = rnode(R_CHAR);
        n->ch = e;
        return n;
    }
    if (c == '*' || c == '+' || c == '?' || c == ')' || c == '|') {
        rp_error(p, "quantifier or delimiter without an atom");
        return NULL;
    }
    rp_get(p);
    RNode *n = rnode(R_CHAR);
    n->ch = c;
    return n;
}

static RNode *rp_repeat(RParser *p) {
    RNode *n = rp_atom(p);
    if (!n) return NULL;
    for (;;) {
        int c = rp_peek(p);
        if (c == '*') {
            rp_get(p);
            RNode *w = rnode(R_STAR); w->a = n; n = w;
        } else if (c == '+') {
            rp_get(p);
            RNode *w = rnode(R_PLUS); w->a = n; n = w;
        } else if (c == '?') {
            rp_get(p);
            RNode *w = rnode(R_OPT); w->a = n; n = w;
        } else {
            break;
        }
        /* A following '?' is the lazy form.  Aurocks records every
         * accepting length, so greediness changes only the order in
         * which lengths are offered, not which lengths exist. */
        if (rp_peek(p) == '?') rp_get(p);
    }
    return n;
}

static RNode *rp_concat(RParser *p) {
    RNode *n = NULL;
    for (;;) {
        int c = rp_peek(p);
        if (c < 0 || c == '|' || c == ')') break;
        RNode *m = rp_repeat(p);
        if (!m) { rfree(n); return NULL; }
        if (!n) {
            n = m;
        } else {
            RNode *cat = rnode(R_CAT);
            cat->a = n;
            cat->b = m;
            n = cat;
        }
    }
    return n ? n : rnode(R_EMPTY);
}

static RNode *rp_alt(RParser *p) {
    RNode *n = rp_concat(p);
    if (!n) return NULL;
    while (rp_peek(p) == '|') {
        rp_get(p);
        RNode *m = rp_concat(p);
        if (!m) { rfree(n); return NULL; }
        RNode *alt = rnode(R_ALT);
        alt->a = n;
        alt->b = m;
        n = alt;
    }
    return n;
}

static RNode *regex_parse(const char *src, size_t len, char *err, size_t errlen) {
    RParser p;
    p.src = src;
    p.len = len;
    p.pos = 0;
    p.err = err;
    p.errlen = errlen;
    p.failed = 0;
    if (errlen) err[0] = '\0';
    RNode *n = rp_alt(&p);
    if (!p.failed && p.pos != p.len) rp_error(&p, "unexpected character in regular expression");
    if (p.failed) { rfree(n); return NULL; }
    return n;
}

/* ---------------------------------------------------------------- */
/* Thompson NFA                                                      */
/* ---------------------------------------------------------------- */

typedef struct {
    int from, to, byte;   /* byte == -1 is an epsilon edge */
} NEdge;

typedef struct {
    NEdge *edges;
    int    nedges, capedges;
    int    nstates;
    int    start, accept;
} Nfa;

typedef struct { int start, end; } Frag;

static int nfa_state(Nfa *n) {
    return n->nstates++;
}

static void nfa_edge(Nfa *n, int from, int to, int byte) {
    if (n->nedges == n->capedges) {
        n->capedges = n->capedges ? n->capedges * 2 : 64;
        n->edges = xrealloc(n->edges, (size_t)n->capedges * sizeof *n->edges);
    }
    n->edges[n->nedges].from = from;
    n->edges[n->nedges].to = to;
    n->edges[n->nedges].byte = byte;
    n->nedges++;
}

static Frag nfa_build(Nfa *nfa, const RNode *n) {
    Frag f;
    switch (n->kind) {
    case R_EMPTY:
        f.start = nfa_state(nfa);
        f.end = nfa_state(nfa);
        nfa_edge(nfa, f.start, f.end, -1);
        return f;
    case R_CHAR:
        f.start = nfa_state(nfa);
        f.end = nfa_state(nfa);
        nfa_edge(nfa, f.start, f.end, n->ch & 255);
        return f;
    case R_ANY:
    case R_CLASS:
        f.start = nfa_state(nfa);
        f.end = nfa_state(nfa);
        for (int c = 0; c < 256; ++c)
            if (set_has(n->cls, c)) nfa_edge(nfa, f.start, f.end, c);
        return f;
    case R_CAT: {
        Frag a = nfa_build(nfa, n->a);
        Frag b = nfa_build(nfa, n->b);
        nfa_edge(nfa, a.end, b.start, -1);
        f.start = a.start;
        f.end = b.end;
        return f;
    }
    case R_ALT: {
        Frag a = nfa_build(nfa, n->a);
        Frag b = nfa_build(nfa, n->b);
        f.start = nfa_state(nfa);
        f.end = nfa_state(nfa);
        nfa_edge(nfa, f.start, a.start, -1);
        nfa_edge(nfa, f.start, b.start, -1);
        nfa_edge(nfa, a.end, f.end, -1);
        nfa_edge(nfa, b.end, f.end, -1);
        return f;
    }
    case R_STAR: {
        Frag a = nfa_build(nfa, n->a);
        f.start = nfa_state(nfa);
        f.end = nfa_state(nfa);
        nfa_edge(nfa, f.start, a.start, -1);
        nfa_edge(nfa, f.start, f.end, -1);
        nfa_edge(nfa, a.end, a.start, -1);
        nfa_edge(nfa, a.end, f.end, -1);
        return f;
    }
    case R_PLUS: {
        Frag a = nfa_build(nfa, n->a);
        f.start = a.start;
        f.end = nfa_state(nfa);
        nfa_edge(nfa, a.end, a.start, -1);
        nfa_edge(nfa, a.end, f.end, -1);
        return f;
    }
    case R_OPT: {
        Frag a = nfa_build(nfa, n->a);
        f.start = nfa_state(nfa);
        f.end = nfa_state(nfa);
        nfa_edge(nfa, f.start, a.start, -1);
        nfa_edge(nfa, f.start, f.end, -1);
        nfa_edge(nfa, a.end, f.end, -1);
        return f;
    }
    default:
        f.start = f.end = -1;
        return f;
    }
}

/* ---------------------------------------------------------------- */
/* Subset construction                                               */
/* ---------------------------------------------------------------- */

typedef struct {
    unsigned char *set;
    int accept;
    int *edge_byte;
    int *edge_next;
    int  nedge, capedge;
} TmpDfa;

static void tmp_add_edge(TmpDfa *s, int byte, int next) {
    if (s->nedge == s->capedge) {
        s->capedge = s->capedge ? s->capedge * 2 : 8;
        s->edge_byte = xrealloc(s->edge_byte, (size_t)s->capedge * sizeof(int));
        s->edge_next = xrealloc(s->edge_next, (size_t)s->capedge * sizeof(int));
    }
    s->edge_byte[s->nedge] = byte;
    s->edge_next[s->nedge] = next;
    s->nedge++;
}

static int bitset_equal(const unsigned char *a, const unsigned char *b, int bytes) {
    return memcmp(a, b, (size_t)bytes) == 0;
}

static void epsilon_closure(const Nfa *nfa, unsigned char *set, int nbytes,
                            int *stack, unsigned char *mark) {
    (void)nbytes;
    memset(mark, 0, (size_t)nfa->nstates);
    int top = 0;
    for (int i = 0; i < nfa->nstates; ++i) {
        if (set[i >> 3] & (1u << (i & 7))) {
            mark[i] = 1;
            stack[top++] = i;
        }
    }
    while (top) {
        int s = stack[--top];
        for (int e = 0; e < nfa->nedges; ++e) {
            if (nfa->edges[e].from == s && nfa->edges[e].byte < 0) {
                int t = nfa->edges[e].to;
                if (!mark[t]) {
                    mark[t] = 1;
                    set[t >> 3] |= (unsigned char)(1u << (t & 7));
                    stack[top++] = t;
                }
            }
        }
    }
}

static int dfa_state_add(TmpDfa **states, int *n, int *cap,
                         const unsigned char *set, int nbytes, int accept) {
    for (int i = 0; i < *n; ++i)
        if (bitset_equal((*states)[i].set, set, nbytes)) return i;
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 16;
        *states = xrealloc(*states, (size_t)*cap * sizeof **states);
    }
    TmpDfa *s = &(*states)[(*n)++];
    memset(s, 0, sizeof *s);
    s->set = xmalloc((size_t)nbytes);
    memcpy(s->set, set, (size_t)nbytes);
    s->accept = accept;
    return *n - 1;
}

static int append_dfa(DfaSet *d, const Nfa *nfa, const RNode *root, int *out_start) {
    int nbytes = (nfa->nstates + 7) / 8;
    unsigned char *set = xcalloc((size_t)nbytes, 1);
    unsigned char *next = xcalloc((size_t)nbytes, 1);
    unsigned char *mark = xcalloc((size_t)nfa->nstates, 1);
    int *stack = xmalloc((size_t)nfa->nstates * sizeof(int));

    set[nfa->start >> 3] |= (unsigned char)(1u << (nfa->start & 7));
    epsilon_closure(nfa, set, nbytes, stack, mark);
    if (set[nfa->accept >> 3] & (1u << (nfa->accept & 7))) {
        free(set); free(next); free(mark); free(stack);
        return -1; /* empty match */
    }

    TmpDfa *states = NULL;
    int nstates = 0, capstates = 0;
    int start = dfa_state_add(&states, &nstates, &capstates, set, nbytes, 0);
    (void)root;

    for (int i = 0; i < nstates; ++i) {
        for (int c = 0; c < 256; ++c) {
            memset(next, 0, (size_t)nbytes);
            int any = 0;
            for (int s = 0; s < nfa->nstates; ++s) {
                if (!(states[i].set[s >> 3] & (1u << (s & 7)))) continue;
                for (int e = 0; e < nfa->nedges; ++e) {
                    if (nfa->edges[e].from == s && nfa->edges[e].byte == c) {
                        int t = nfa->edges[e].to;
                        next[t >> 3] |= (unsigned char)(1u << (t & 7));
                        any = 1;
                    }
                }
            }
            if (!any) continue;
            epsilon_closure(nfa, next, nbytes, stack, mark);
            int accept = (next[nfa->accept >> 3] & (1u << (nfa->accept & 7))) != 0;
            int j = dfa_state_add(&states, &nstates, &capstates, next, nbytes, accept);
            tmp_add_edge(&states[i], c, j);
        }
    }

    /* Append this terminal's states and edges to the shared DFA set. */
    int base = d->nstates;
    if (d->nstates + nstates > d->capstates) {
        while (d->capstates < d->nstates + nstates)
            d->capstates = d->capstates ? d->capstates * 2 : 32;
        d->states = xrealloc(d->states, (size_t)d->capstates * sizeof *d->states);
    }
    for (int i = 0; i < nstates; ++i) {
        DfaState *ds = &d->states[base + i];
        ds->accept = states[i].accept;
        ds->edge_start = d->nedges;
        ds->edge_count = states[i].nedge;
        for (int e = 0; e < states[i].nedge; ++e) {
            if (d->nedges == d->capedges) {
                d->capedges = d->capedges ? d->capedges * 2 : 64;
                d->edge_byte = xrealloc(d->edge_byte, (size_t)d->capedges * sizeof(int));
                d->edge_next = xrealloc(d->edge_next, (size_t)d->capedges * sizeof(int));
            }
            d->edge_byte[d->nedges] = states[i].edge_byte[e];
            d->edge_next[d->nedges] = base + states[i].edge_next[e];
            d->nedges++;
        }
    }
    d->nstates += nstates;

    if (d->nterm_dfa == d->capterm_dfa) {
        d->capterm_dfa = d->capterm_dfa ? d->capterm_dfa * 2 : 8;
        d->term_dfa = xrealloc(d->term_dfa, (size_t)d->capterm_dfa * sizeof *d->term_dfa);
    }
    d->term_dfa[d->nterm_dfa].start = base;
    d->term_dfa[d->nterm_dfa].nstates = nstates;
    d->nterm_dfa++;
    *out_start = start + base;

    for (int i = 0; i < nstates; ++i) {
        free(states[i].set);
        free(states[i].edge_byte);
        free(states[i].edge_next);
    }
    free(states);
    free(set);
    free(next);
    free(mark);
    free(stack);
    return 0;
}

DfaSet *dfa_new(void) {
    return xcalloc(1, sizeof(DfaSet));
}

void dfa_free(DfaSet *d) {
    if (!d) return;
    free(d->states);
    free(d->edge_byte);
    free(d->edge_next);
    free(d->term_dfa);
    free(d);
}

int dfa_add_terminal(DfaSet *d, const char *pattern, size_t len,
                     char *err, size_t errlen) {
    RNode *root = regex_parse(pattern, len, err, errlen);
    if (!root) return -1;
    Nfa nfa;
    memset(&nfa, 0, sizeof nfa);
    Frag f = nfa_build(&nfa, root);
    nfa.start = f.start;
    nfa.accept = f.end;
    int out_start = -1;
    int rc = append_dfa(d, &nfa, root, &out_start);
    if (rc != 0) snprintf(err, errlen, "pattern matches the empty string");
    free(nfa.edges);
    rfree(root);
    return rc == 0 ? d->nterm_dfa - 1 : -1;
}

int dfa_match_longest(const DfaSet *d, int term,
                      const unsigned char *input, size_t len, size_t pos) {
    if (term < 0 || term >= d->nterm_dfa) return -1;
    int state = d->term_dfa[term].start;
    int best = -1;
    size_t k = 0;
    for (;;) {
        if (d->states[state].accept && k > 0) best = (int)k;
        if (pos + k >= len) break;
        int byte = input[pos + k];
        int next = -1;
        int off = d->states[state].edge_start;
        int cnt = d->states[state].edge_count;
        for (int e = 0; e < cnt; ++e) {
            if (d->edge_byte[off + e] == byte) {
                next = d->edge_next[off + e];
                break;
            }
        }
        if (next < 0) break;
        state = next;
        k++;
    }
    return best;
}
