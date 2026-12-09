/* grammar.c -- read a .g file and resolve its symbols.
 *
 * The surface language is deliberately small:
 *
 *     %name Calc
 *     %terminal NUM /[0-9]+/
 *     %terminal ID  /[A-Za-z_][A-Za-z0-9_]* /
 *     %ignore /[ \t\r\n]+/
 *     %start expr
 *     %%
 *     expr : expr "+" term | term ;
 *     term : term "*" atom | atom ;
 *     atom : NUM | ID | "(" expr ")" ;
 *
 * A grammar is scannerless: every terminal is a regular expression that
 * the generated parser matches directly against the input bytes.  The
 * optional %ignore patterns describe layout between terminals and are
 * the one place where Aurocks behaves like a conventional scanner.
 */
#include "aurocks.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *src;
    size_t      len;
    size_t      pos;
    int         line;
    Grammar    *g;
    int         first_lhs;
    char       *start_name;
    int         ignore_count;
    int         literal_count;
    int         regex_count;
    int         saw_rules;
} GP;

static void gp_error(GP *p, const char *msg) {
    die("%s:%d: %s", "grammar", p->line, msg);
}

static int gp_eof(GP *p) {
    return p->pos >= p->len;
}

static int gp_peek_raw(GP *p) {
    return gp_eof(p) ? -1 : (unsigned char)p->src[p->pos];
}

static int gp_get(GP *p) {
    if (gp_eof(p)) return -1;
    int c = (unsigned char)p->src[p->pos++];
    if (c == '\n') p->line++;
    return c;
}

static void gp_skip(GP *p) {
    for (;;) {
        int c = gp_peek_raw(p);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v') {
            gp_get(p);
            continue;
        }
        if (c == '#') {
            while ((c = gp_get(p)) >= 0 && c != '\n') { }
            continue;
        }
        if (c == '/' && p->pos + 1 < p->len && p->src[p->pos + 1] == '/') {
            gp_get(p); gp_get(p);
            while ((c = gp_get(p)) >= 0 && c != '\n') { }
            continue;
        }
        if (c == '/' && p->pos + 1 < p->len && p->src[p->pos + 1] == '*') {
            gp_get(p); gp_get(p);
            for (;;) {
                if (gp_eof(p)) gp_error(p, "unterminated comment");
                if (gp_peek_raw(p) == '*' && p->pos + 1 < p->len &&
                    p->src[p->pos + 1] == '/') {
                    gp_get(p); gp_get(p);
                    break;
                }
                gp_get(p);
            }
            continue;
        }
        return;
    }
}

static int is_ident_start(int c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static int is_ident_char(int c) {
    return is_ident_start(c) || (c >= '0' && c <= '9');
}

static char *gp_ident(GP *p) {
    gp_skip(p);
    if (!is_ident_start(gp_peek_raw(p))) gp_error(p, "expected an identifier");
    Str s;
    str_init(&s);
    while (is_ident_char(gp_peek_raw(p))) str_push(&s, (char)gp_get(p));
    return str_take(&s);
}

static void expect_char(GP *p, int want) {
    gp_skip(p);
    int got = gp_get(p);
    if (got != want) {
        char msg[80];
        snprintf(msg, sizeof msg, "expected '%c'", want);
        gp_error(p, msg);
    }
}

/* Read /.../ preserving backslash escapes for the regex compiler. */
static Str gp_regex(GP *p) {
    gp_skip(p);
    if (gp_peek_raw(p) != '/') gp_error(p, "expected a /regular expression/");
    gp_get(p);
    Str s;
    str_init(&s);
    for (;;) {
        int c = gp_get(p);
        if (c < 0) gp_error(p, "unterminated regular expression");
        if (c == '/') break;
        if (c == '\\') {
            int d = gp_get(p);
            if (d < 0) gp_error(p, "unterminated escape in regular expression");
            str_push(&s, '\\');
            str_push(&s, (char)d);
        } else if (c == '\n') {
            gp_error(p, "newline inside regular expression");
        } else {
            str_push(&s, (char)c);
        }
    }
    return s;
}

static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Read a quoted byte string.  Escapes are decoded here because a quoted
 * literal denotes bytes, not regular-expression source. */
static Str gp_quoted(GP *p) {
    gp_skip(p);
    int quote = gp_get(p);
    if (quote != '"' && quote != '\'') gp_error(p, "expected a quoted literal");
    Str s;
    str_init(&s);
    for (;;) {
        int c = gp_get(p);
        if (c < 0) gp_error(p, "unterminated quoted literal");
        if (c == quote) break;
        if (c == '\n') gp_error(p, "newline inside quoted literal");
        if (c != '\\') {
            str_push(&s, (char)c);
            continue;
        }
        int d = gp_get(p);
        switch (d) {
        case 'n': str_push(&s, '\n'); break;
        case 'r': str_push(&s, '\r'); break;
        case 't': str_push(&s, '\t'); break;
        case 'f': str_push(&s, '\f'); break;
        case 'v': str_push(&s, '\v'); break;
        case '\\': str_push(&s, '\\'); break;
        case '\'': str_push(&s, '\''); break;
        case '"': str_push(&s, '"'); break;
        case 'x': {
            int a = hexval(gp_get(p));
            int b = hexval(gp_get(p));
            if (a < 0 || b < 0) gp_error(p, "bad \\x escape in literal");
            str_push(&s, (char)((a << 4) | b));
            break;
        }
        default:
            if (d < 0) gp_error(p, "unterminated escape in literal");
            /* Unknown escapes denote the character itself. */
            str_push(&s, (char)d);
            break;
        }
    }
    return s;
}

static void append_regex_literal(Str *out, const char *s, size_t n) {
    static const char meta[] = ".^$*+?()[]{}|\\";
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\n') { str_append_cstr(out, "\\n"); continue; }
        if (c == '\r') { str_append_cstr(out, "\\r"); continue; }
        if (c == '\t') { str_append_cstr(out, "\\t"); continue; }
        if (c == '\f') { str_append_cstr(out, "\\f"); continue; }
        if (c == '\v') { str_append_cstr(out, "\\v"); continue; }
        if (c == '/') { str_append_cstr(out, "\\/"); continue; }
        if (strchr(meta, (int)c)) str_push(out, '\\');
        str_push(out, (char)c);
    }
}

static int same_pattern(const Terminal *t, const char *pat, size_t len) {
    return t->pattern.len == len && memcmp(t->pattern.data, pat, len) == 0;
}

static int find_literal_pattern(const Grammar *g, const char *pat, size_t len) {
    for (int i = 0; i < g->nterms; ++i)
        if (g->terms[i].literal && same_pattern(&g->terms[i], pat, len))
            return i;
    return -1;
}

static int add_literal_terminal(GP *p, Str *bytes) {
    Str pat;
    str_init(&pat);
    append_regex_literal(&pat, bytes->data, bytes->len);
    int existing = find_literal_pattern(p->g, pat.data, pat.len);
    if (existing >= 0) {
        str_free(&pat);
        str_free(bytes);
        return existing;
    }
    char name[32];
    snprintf(name, sizeof name, "$lit%d", p->literal_count++);
    grammar_add_terminal(p->g, name, pat.data, pat.len, 0, 1);
    str_free(&pat);
    str_free(bytes);
    return p->g->nterms - 1;
}

static int add_regex_terminal(GP *p, Str *pattern) {
    char name[32];
    snprintf(name, sizeof name, "$rx%d", p->regex_count++);
    grammar_add_terminal(p->g, name, pattern->data, pattern->len, 0, 0);
    str_free(pattern);
    return p->g->nterms - 1;
}

Grammar *grammar_parse(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) die("cannot open grammar '%s'", path);
    if (fseek(f, 0, SEEK_END) != 0) die("cannot seek grammar '%s'", path);
    long n = ftell(f);
    if (n < 0) die("cannot size grammar '%s'", path);
    rewind(f);
    char *src = xmalloc((size_t)n + 1);
    size_t got = fread(src, 1, (size_t)n, f);
    fclose(f);
    src[got] = '\0';

    Grammar *g = xcalloc(1, sizeof *g);
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    size_t blen = strlen(base);
    if (blen > 2 && strcmp(base + blen - 2, ".g") == 0) blen -= 2;
    g->name = xmalloc(blen + 1);
    memcpy(g->name, base, blen);
    g->name[blen] = '\0';
    g->start_nt = -1;

    GP p;
    memset(&p, 0, sizeof p);
    p.src = src;
    p.len = got;
    p.line = 1;
    p.g = g;
    p.first_lhs = -1;
    p.start_name = NULL;

    /* ---- directives ------------------------------------------------ */
    for (;;) {
        gp_skip(&p);
        if (gp_eof(&p)) gp_error(&p, "missing %% before the rule section");
        if (gp_peek_raw(&p) != '%') gp_error(&p, "expected a % directive");
        gp_get(&p);
        if (gp_peek_raw(&p) == '%') {
            gp_get(&p);
            break;
        }
        char *word = gp_ident(&p);
        if (strcmp(word, "name") == 0) {
            char *name = gp_ident(&p);
            free(g->name);
            g->name = name;
        } else if (strcmp(word, "start") == 0) {
            free(p.start_name);
            p.start_name = gp_ident(&p);
        } else if (strcmp(word, "terminal") == 0) {
            char *name = gp_ident(&p);
            if (grammar_find_terminal(g, name) >= 0)
                die("%s:%d: duplicate terminal '%s'", path, p.line, name);
            gp_skip(&p);
            if (gp_peek_raw(&p) == '/') {
                Str pat = gp_regex(&p);
                grammar_add_terminal(g, name, pat.data, pat.len, 0, 0);
                str_free(&pat);
            } else if (gp_peek_raw(&p) == '"' || gp_peek_raw(&p) == '\'') {
                Str bytes = gp_quoted(&p);
                Str pat;
                str_init(&pat);
                append_regex_literal(&pat, bytes.data, bytes.len);
                grammar_add_terminal(g, name, pat.data, pat.len, 0, 1);
                str_free(&pat);
                str_free(&bytes);
            } else {
                gp_error(&p, "terminal needs a /regex/ or a quoted literal");
            }
            free(name);
        } else if (strcmp(word, "ignore") == 0) {
            Str pat;
            gp_skip(&p);
            if (gp_peek_raw(&p) == '/') {
                pat = gp_regex(&p);
            } else if (gp_peek_raw(&p) == '"' || gp_peek_raw(&p) == '\'') {
                Str bytes = gp_quoted(&p);
                str_init(&pat);
                append_regex_literal(&pat, bytes.data, bytes.len);
                str_free(&bytes);
            } else {
                gp_error(&p, "%ignore needs a /regex/ or a quoted literal");
            }
            char name[32];
            snprintf(name, sizeof name, "$ignore%d", p.ignore_count++);
            grammar_add_terminal(g, name, pat.data, pat.len, 1, 0);
            str_free(&pat);
        } else {
            die("%s:%d: unknown directive %%%s", path, p.line, word);
        }
        free(word);
    }

    /* ---- rules ----------------------------------------------------- */
    for (;;) {
        gp_skip(&p);
        if (gp_eof(&p)) break;
        if (gp_peek_raw(&p) == '%' && p.pos + 1 < p.len && p.src[p.pos + 1] == '%') {
            gp_get(&p); gp_get(&p);
            break;
        }
        char *lhs_name = gp_ident(&p);
        int lhs = grammar_add_nt(g, lhs_name);
        if (p.first_lhs < 0) p.first_lhs = lhs;
        free(lhs_name);
        expect_char(&p, ':');
        for (;;) {
            IntVec rhs;
            intvec_init(&rhs);
            for (;;) {
                gp_skip(&p);
                int c = gp_peek_raw(&p);
                if (c < 0 || c == '|' || c == ';') break;
                if (c == '"' || c == '\'') {
                    Str bytes = gp_quoted(&p);
                    intvec_push(&rhs, add_literal_terminal(&p, &bytes));
                } else if (c == '/') {
                    Str pat = gp_regex(&p);
                    intvec_push(&rhs, add_regex_terminal(&p, &pat));
                } else if (c == '%' && p.pos + 6 <= p.len &&
                           memcmp(p.src + p.pos, "%empty", 6) == 0) {
                    p.pos += 6;
                    /* explicit empty alternative */
                } else if (is_ident_start(c)) {
                    char *sym = gp_ident(&p);
                    int t = grammar_find_terminal(g, sym);
                    if (t >= 0) {
                        intvec_push(&rhs, t);
                    } else {
                        /* Negative ids keep nonterminals distinct while
                         * inline literals are still adding terminals.  A
                         * final pass rewrites them to nterms + nt. */
                        intvec_push(&rhs, -1 - grammar_add_nt(g, sym));
                    }
                    free(sym);
                } else {
                    gp_error(&p, "expected a grammar symbol");
                }
            }
            grammar_add_rule(g, lhs, &rhs);
            p.saw_rules = 1;
            gp_skip(&p);
            if (gp_peek_raw(&p) == '|') {
                gp_get(&p);
                continue;
            }
            if (gp_peek_raw(&p) == ';') {
                gp_get(&p);
                break;
            }
            gp_error(&p, "expected '|' or ';' after an alternative");
        }
    }

    if (!p.saw_rules) gp_error(&p, "grammar contains no rules");
    if (p.start_name) {
        int s = grammar_find_nt(g, p.start_name);
        if (s < 0) die("%s: start symbol '%s' is not defined", path, p.start_name);
        g->start_nt = s;
    } else {
        g->start_nt = p.first_lhs;
    }
    free(p.start_name);
    free(src);
    /* Resolve nonterminal placeholders now that the terminal count is
     * final.  See the negative-id note in the rule loop. */
    for (int i = 0; i < g->nrules; ++i) {
        for (size_t j = 0; j < g->rules[i].rhs.len; ++j) {
            int s = g->rules[i].rhs.data[j];
            if (s < 0) g->rules[i].rhs.data[j] = g->nterms + (-1 - s);
        }
    }
    grammar_validate(g);
    return g;
}

/* ---------------------------------------------------------------- */

void grammar_add_terminal(Grammar *g, const char *name,
                          const char *pattern, size_t len,
                          int ignore, int literal) {
    if (g->nterms == g->capterms) {
        g->capterms = g->capterms ? g->capterms * 2 : 8;
        g->terms = xrealloc(g->terms, (size_t)g->capterms * sizeof *g->terms);
    }
    Terminal *t = &g->terms[g->nterms++];
    t->name = xstrdup(name);
    str_init(&t->pattern);
    str_append(&t->pattern, pattern, len);
    t->ignore = ignore;
    t->literal = literal;
}

int grammar_find_terminal(const Grammar *g, const char *name) {
    for (int i = 0; i < g->nterms; ++i)
        if (strcmp(g->terms[i].name, name) == 0) return i;
    return -1;
}

int grammar_find_nt(const Grammar *g, const char *name) {
    for (int i = 0; i < g->nnts; ++i)
        if (strcmp(g->nts[i], name) == 0) return i;
    return -1;
}

int grammar_add_nt(Grammar *g, const char *name) {
    int old = grammar_find_nt(g, name);
    if (old >= 0) return old;
    if (g->nnts == g->capnts) {
        g->capnts = g->capnts ? g->capnts * 2 : 8;
        g->nts = xrealloc(g->nts, (size_t)g->capnts * sizeof *g->nts);
    }
    g->nts[g->nnts] = xstrdup(name);
    return g->nnts++;
}

void grammar_add_rule(Grammar *g, int lhs, IntVec *rhs) {
    if (g->nrules == g->caprules) {
        g->caprules = g->caprules ? g->caprules * 2 : 16;
        g->rules = xrealloc(g->rules, (size_t)g->caprules * sizeof *g->rules);
    }
    Rule *r = &g->rules[g->nrules++];
    r->lhs = lhs;
    r->rhs = *rhs;
    intvec_init(rhs);
    if ((int)r->rhs.len > g->max_rhs) g->max_rhs = (int)r->rhs.len;
}

void grammar_validate(Grammar *g) {
    if (g->start_nt < 0) die("grammar has no start symbol");
    unsigned char *has_rule = xcalloc((size_t)g->nnts, 1);
    for (int i = 0; i < g->nrules; ++i) {
        Rule *r = &g->rules[i];
        if (r->lhs < 0 || r->lhs >= g->nnts) die("internal: bad rule lhs");
        has_rule[r->lhs] = 1;
        for (size_t j = 0; j < r->rhs.len; ++j) {
            int s = r->rhs.data[j];
            if (s >= g->nterms && s - g->nterms >= g->nnts)
                die("internal: bad symbol in rule %d", i + 1);
        }
    }
    for (int i = 0; i < g->nnts; ++i) {
        if (!has_rule[i])
            die("nonterminal '%s' has no rules", g->nts[i]);
    }
    /* Reachability is a warning, not an error: a grammar may deliberately
     * keep a fragment for later use. */
    unsigned char *reach = xcalloc((size_t)g->nnts, 1);
    IntVec work;
    intvec_init(&work);
    intvec_push(&work, g->start_nt);
    reach[g->start_nt] = 1;
    while (work.len) {
        int nt = work.data[--work.len];
        for (int i = 0; i < g->nrules; ++i) {
            if (g->rules[i].lhs != nt) continue;
            for (size_t j = 0; j < g->rules[i].rhs.len; ++j) {
                int s = g->rules[i].rhs.data[j];
                if (s >= g->nterms) {
                    int k = s - g->nterms;
                    if (!reach[k]) {
                        reach[k] = 1;
                        intvec_push(&work, k);
                    }
                }
            }
        }
    }
    for (int i = 0; i < g->nnts; ++i)
        if (!reach[i])
            fprintf(stderr, "aurock: warning: unreachable nonterminal '%s'\n", g->nts[i]);
    intvec_free(&work);
    free(reach);
    free(has_rule);
}

void grammar_dump(const Grammar *g, FILE *out) {
    fprintf(out, "grammar %s\n", g->name);
    fprintf(out, "terminals:\n");
    for (int i = 0; i < g->nterms; ++i) {
        fprintf(out, "  %3d %-14s %s /%.*s/\n", i, g->terms[i].name,
                g->terms[i].ignore ? "ignore" : "match ",
                (int)g->terms[i].pattern.len, g->terms[i].pattern.data);
    }
    fprintf(out, "nonterminals:\n");
    for (int i = 0; i < g->nnts; ++i)
        fprintf(out, "  %3d %s%s\n", i, g->nts[i],
                i == g->start_nt ? " (start)" : "");
    fprintf(out, "rules (user rules are numbered from 1):\n");
    for (int i = 0; i < g->nrules; ++i) {
        fprintf(out, "  %3d %s ->", i + 1, g->nts[g->rules[i].lhs]);
        if (g->rules[i].rhs.len == 0) fprintf(out, " /* empty */");
        for (size_t j = 0; j < g->rules[i].rhs.len; ++j) {
            int s = g->rules[i].rhs.data[j];
            if (s < g->nterms) fprintf(out, " %s", g->terms[s].name);
            else fprintf(out, " %s", g->nts[s - g->nterms]);
        }
        fputc('\n', out);
    }
}

void grammar_free(Grammar *g) {
    if (!g) return;
    free(g->name);
    for (int i = 0; i < g->nterms; ++i) {
        free(g->terms[i].name);
        str_free(&g->terms[i].pattern);
    }
    free(g->terms);
    for (int i = 0; i < g->nnts; ++i) free(g->nts[i]);
    free(g->nts);
    for (int i = 0; i < g->nrules; ++i) intvec_free(&g->rules[i].rhs);
    free(g->rules);
    free(g);
}
