/* lr.c -- LR(0) item sets and SLR(1) action/goto tables.
 *
 * Aurocks keeps every conflicting action.  Deterministic LR would reject
 * the grammar at this point; the GLR driver instead explores each action.
 * SLR lookahead is a filter, not a promise of determinism: a reduction is
 * offered on t exactly when t can follow the reduced nonterminal, which is
 * sound for recognition even when the state also offers another action.
 */
#include "aurocks.h"

#include <stdlib.h>
#include <string.h>

#define ITEM_SHIFT 1024
#define ITEM_MAX_RHS 1023

typedef struct {
    int  lhs;
    int  len;
    int *rhs;
} LrRule;

typedef struct {
    IntVec items;   /* sorted, encoded rule * ITEM_SHIFT + dot */
    int   *trans;   /* one entry per grammar symbol, -1 when absent */
} State;

typedef struct {
    State *states;
    int    nstates, capstates;
} StateSet;

typedef struct {
    Grammar *g;
    LrRule  *rules;
    int      nrules;
    int      nterms, nnts;
    int      nsyms;
    IntVec  *by_nt;      /* LR rule numbers grouped by lhs */
    StateSet set;
} Builder;

static int item_rule(int item) { return item / ITEM_SHIFT; }
static int item_dot(int item)  { return item % ITEM_SHIFT; }
static int make_item(int rule, int dot) { return rule * ITEM_SHIFT + dot; }

static int sym_is_nt(const Builder *b, int s) { return s >= b->nterms; }

/* ---------------------------------------------------------------- */

static void closure(Builder *b, IntVec *items) {
    int nitems = b->nrules * ITEM_SHIFT;
    unsigned char *seen = xcalloc((size_t)nitems, 1);
    IntVec out;
    intvec_init(&out);
    for (size_t i = 0; i < items->len; ++i) {
        int it = items->data[i];
        if (it >= 0 && it < nitems && !seen[it]) {
            seen[it] = 1;
            intvec_push(&out, it);
        }
    }
    for (size_t i = 0; i < out.len; ++i) {
        int it = out.data[i];
        int r = item_rule(it);
        int d = item_dot(it);
        if (d >= b->rules[r].len) continue;
        int s = b->rules[r].rhs[d];
        if (!sym_is_nt(b, s)) continue;
        int nt = s - b->nterms;
        for (size_t k = 0; k < b->by_nt[nt].len; ++k) {
            int nr = b->by_nt[nt].data[k];
            int ni = make_item(nr, 0);
            if (!seen[ni]) {
                seen[ni] = 1;
                intvec_push(&out, ni);
            }
        }
    }
    intvec_sort(&out);
    intvec_free(items);
    *items = out;
    free(seen);
}

static int state_find(const Builder *b, const IntVec *items) {
    for (int i = 0; i < b->set.nstates; ++i) {
        const IntVec *v = &b->set.states[i].items;
        if (v->len != items->len) continue;
        if (v->len == 0 || memcmp(v->data, items->data, v->len * sizeof(int)) == 0)
            return i;
    }
    return -1;
}

static int state_add(Builder *b, IntVec *items) {
    closure(b, items);
    int found = state_find(b, items);
    if (found >= 0) {
        intvec_free(items);
        return found;
    }
    if (b->set.nstates == b->set.capstates) {
        b->set.capstates = b->set.capstates ? b->set.capstates * 2 : 32;
        b->set.states = xrealloc(b->set.states,
                                 (size_t)b->set.capstates * sizeof *b->set.states);
    }
    State *s = &b->set.states[b->set.nstates];
    s->items = *items;
    intvec_init(items);
    s->trans = xmalloc((size_t)b->nsyms * sizeof(int));
    for (int i = 0; i < b->nsyms; ++i) s->trans[i] = -1;
    return b->set.nstates++;
}

static void build_states(Builder *b) {
    IntVec start;
    intvec_init(&start);
    intvec_push(&start, make_item(0, 0));
    state_add(b, &start);

    for (int i = 0; i < b->set.nstates; ++i) {
        State *s = &b->set.states[i];
        for (int sym = 0; sym < b->nsyms; ++sym) {
            IntVec adv;
            intvec_init(&adv);
            for (size_t k = 0; k < s->items.len; ++k) {
                int it = s->items.data[k];
                int r = item_rule(it);
                int d = item_dot(it);
                if (d < b->rules[r].len && b->rules[r].rhs[d] == sym)
                    intvec_push(&adv, make_item(r, d + 1));
            }
            if (adv.len == 0) {
                intvec_free(&adv);
                continue;
            }
            int j = state_add(b, &adv);
            s = &b->set.states[i]; /* state_add may reallocate */
            s->trans[sym] = j;
        }
    }
}

/* ---------------------------------------------------------------- */
/* FIRST and FOLLOW                                                  */
/* ---------------------------------------------------------------- */

static void first_follow(Builder *b, unsigned char **first_out,
                         unsigned char **follow_out, unsigned char **nullable_out) {
    int n = b->nnts;
    int cols = b->nterms + 1; /* last column is EOF */
    unsigned char *nullable = xcalloc((size_t)n, 1);
    unsigned char *first = xcalloc((size_t)n * (size_t)cols, 1);
    unsigned char *follow = xcalloc((size_t)n * (size_t)cols, 1);
    int changed = 1;

    while (changed) {
        changed = 0;
        for (int r = 0; r < b->nrules; ++r) {
            LrRule *rule = &b->rules[r];
            int lhs = rule->lhs;
            /* FIRST of the whole right-hand side. */
            int all_nullable = 1;
            for (int j = 0; j < rule->len; ++j) {
                int s = rule->rhs[j];
                if (sym_is_nt(b, s)) {
                    int nt = s - b->nterms;
                    for (int t = 0; t < cols; ++t) {
                        if (first[nt * cols + t] && !first[lhs * cols + t]) {
                            first[lhs * cols + t] = 1;
                            changed = 1;
                        }
                    }
                    if (!nullable[nt]) { all_nullable = 0; break; }
                } else {
                    if (!first[lhs * cols + s]) {
                        first[lhs * cols + s] = 1;
                        changed = 1;
                    }
                    all_nullable = 0;
                    break;
                }
            }
            if (all_nullable && !nullable[lhs]) {
                nullable[lhs] = 1;
                changed = 1;
            }
        }
    }

    follow[b->g->start_nt * cols + b->nterms] = 1;

    changed = 1;
    while (changed) {
        changed = 0;
        for (int r = 0; r < b->nrules; ++r) {
            LrRule *rule = &b->rules[r];
            for (int j = 0; j < rule->len; ++j) {
                int s = rule->rhs[j];
                if (!sym_is_nt(b, s)) continue;
                int nt = s - b->nterms;
                int rest_nullable = 1;
                for (int k = j + 1; k < rule->len; ++k) {
                    int q = rule->rhs[k];
                    if (sym_is_nt(b, q)) {
                        int qn = q - b->nterms;
                        for (int t = 0; t < cols; ++t) {
                            if (first[qn * cols + t] && !follow[nt * cols + t]) {
                                follow[nt * cols + t] = 1;
                                changed = 1;
                            }
                        }
                        if (!nullable[qn]) { rest_nullable = 0; break; }
                    } else {
                        if (!follow[nt * cols + q]) {
                            follow[nt * cols + q] = 1;
                            changed = 1;
                        }
                        rest_nullable = 0;
                        break;
                    }
                }
                if (rest_nullable) {
                    int lhs = rule->lhs;
                    for (int t = 0; t < cols; ++t) {
                        if (follow[lhs * cols + t] && !follow[nt * cols + t]) {
                            follow[nt * cols + t] = 1;
                            changed = 1;
                        }
                    }
                }
            }
        }
    }

    *first_out = first;
    *follow_out = follow;
    *nullable_out = nullable;
}

/* ---------------------------------------------------------------- */

static void action_add(IntVec *v, int kind, int arg) {
    int code = kind * 1000000 + arg;
    if (!intvec_contains(v, code)) intvec_push(v, code);
}

LrTables *lr_build(Grammar *g, int verbose) {
    if (g->max_rhs > ITEM_MAX_RHS)
        die("a right-hand side may contain at most %d symbols", ITEM_MAX_RHS);

    Builder b;
    memset(&b, 0, sizeof b);
    b.g = g;
    b.nterms = g->nterms;
    b.nnts = g->nnts;
    b.nsyms = g->nterms + g->nnts;
    b.nrules = g->nrules + 1;
    b.rules = xcalloc((size_t)b.nrules, sizeof *b.rules);
    b.by_nt = xcalloc((size_t)b.nnts, sizeof *b.by_nt);
    for (int i = 0; i < b.nnts; ++i) intvec_init(&b.by_nt[i]);

    /* Rule 0 is augmented: S' -> S. */
    b.rules[0].lhs = g->start_nt;
    b.rules[0].len = 1;
    b.rules[0].rhs = xmalloc(sizeof(int));
    b.rules[0].rhs[0] = g->nterms + g->start_nt;
    for (int i = 0; i < g->nrules; ++i) {
        b.rules[i + 1].lhs = g->rules[i].lhs;
        b.rules[i + 1].len = (int)g->rules[i].rhs.len;
        b.rules[i + 1].rhs = xmalloc((size_t)(b.rules[i + 1].len ? b.rules[i + 1].len : 1) * sizeof(int));
        memcpy(b.rules[i + 1].rhs, g->rules[i].rhs.data,
               (size_t)b.rules[i + 1].len * sizeof(int));
        intvec_push(&b.by_nt[g->rules[i].lhs], i + 1);
    }

    build_states(&b);

    unsigned char *first, *follow, *nullable;
    first_follow(&b, &first, &follow, &nullable);
    (void)first;
    (void)nullable;

    int cols = b.nterms + 1;
    int entries = b.set.nstates * cols;
    IntVec *acts = xcalloc((size_t)entries, sizeof *acts);
    for (int i = 0; i < entries; ++i) intvec_init(&acts[i]);

    for (int si = 0; si < b.set.nstates; ++si) {
        State *s = &b.set.states[si];
        for (size_t k = 0; k < s->items.len; ++k) {
            int it = s->items.data[k];
            int r = item_rule(it);
            int d = item_dot(it);
            LrRule *rule = &b.rules[r];
            if (d < rule->len) {
                int sym = rule->rhs[d];
                if (!sym_is_nt(&b, sym)) {
                    int j = s->trans[sym];
                    if (j >= 0) action_add(&acts[si * cols + sym], 1, j);
                }
            } else if (r == 0) {
                action_add(&acts[si * cols + b.nterms], 3, 0);
            } else {
                int lhs = rule->lhs;
                for (int t = 0; t < cols; ++t)
                    if (follow[lhs * cols + t])
                        action_add(&acts[si * cols + t], 2, r);
            }
        }
    }

    LrTables *t = xcalloc(1, sizeof *t);
    t->nstates = b.set.nstates;
    t->nterms = b.nterms;
    t->nnts = b.nnts;
    t->max_rhs = g->max_rhs;
    t->action_off = xcalloc((size_t)(entries + 1), sizeof(int));
    t->action_count = xcalloc((size_t)entries, sizeof(int));
    int total = 0;
    for (int i = 0; i < entries; ++i) {
        intvec_sort(&acts[i]);
        t->action_off[i] = total;
        t->action_count[i] = (int)acts[i].len;
        total += (int)acts[i].len;
        if (acts[i].len > 1) t->conflicts++;
    }
    t->action_off[entries] = total;
    t->action_data = xmalloc((size_t)(total ? total * 2 : 2) * sizeof(int));
    t->nactions = total;
    int p = 0;
    for (int i = 0; i < entries; ++i) {
        for (size_t k = 0; k < acts[i].len; ++k) {
            int code = acts[i].data[k];
            t->action_data[p++] = code / 1000000;
            t->action_data[p++] = code % 1000000;
        }
        intvec_free(&acts[i]);
    }
    free(acts);

    size_t ngotos = (size_t)b.set.nstates * (size_t)b.nnts;
    t->go = xmalloc((ngotos ? ngotos : 1) * sizeof(int));
    for (int si = 0; si < b.set.nstates; ++si)
        for (int nt = 0; nt < b.nnts; ++nt) {
            int j = b.set.states[si].trans[b.nterms + nt];
            t->go[si * b.nnts + nt] = j;
        }

    t->accept_state = -1;
    for (int si = 0; si < b.set.nstates; ++si) {
        for (size_t k = 0; k < b.set.states[si].items.len; ++k) {
            int it = b.set.states[si].items.data[k];
            if (item_rule(it) == 0 && item_dot(it) == 1) {
                t->accept_state = si;
                break;
            }
        }
        if (t->accept_state >= 0) break;
    }

    if (verbose) {
        fprintf(stderr, "aurock: %d states, %d rules, %d terminals, %d conflicts\n",
                t->nstates, b.nrules - 1, b.nterms, t->conflicts);
    }

    for (int i = 0; i < b.nrules; ++i) free(b.rules[i].rhs);
    free(b.rules);
    for (int i = 0; i < b.nnts; ++i) intvec_free(&b.by_nt[i]);
    free(b.by_nt);
    for (int i = 0; i < b.set.nstates; ++i) {
        intvec_free(&b.set.states[i].items);
        free(b.set.states[i].trans);
    }
    free(b.set.states);
    free(first);
    free(follow);
    free(nullable);
    return t;
}

void lr_free(LrTables *t) {
    if (!t) return;
    free(t->action_off);
    free(t->action_count);
    free(t->action_data);
    free(t->go);
    free(t);
}

const char *lr_action_name(int kind) {
    switch (kind) {
    case 1: return "shift";
    case 2: return "reduce";
    case 3: return "accept";
    default: return "error";
    }
}
