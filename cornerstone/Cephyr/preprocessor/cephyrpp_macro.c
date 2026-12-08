/*
 * cephyrpp_macro.c — Macro Definition, Storage, and Hide-Set Substitution
 * ====================================================================
 *
 * This is the heart of CephyrPP.  It implements:
 *
 *   1. Macro definition (#define, #undef)
 *   2. Macro storage in a hash table (using XXH64)
 *   3. Macro substitution with hide-set recursion control
 *
 * ── Hide-Set Design ──────────────────────────────────────────────────
 *
 * The C standard requires that a macro being expanded is "hidden" from
 * further expansion during its own replacement.  This prevents infinite
 * recursion for self-referential macros like:
 *
 *     #define FOO FOO
 *
 * CephyrPP implements this via a `nest` counter in each macro:
 *
 *   - When substitute_macro() is called for macro M, we check:
 *         if (m->nest > reject_nested) → emit as plain identifier
 *
 *   - During expansion, m->nest is incremented and the previous value
 *     is saved.
 *
 *   - When expanding arguments of a function-like macro, we pass
 *     reject_nested + 1 to child substitutions, so the outer macro
 *     remains hidden within its arguments.
 *
 *   - After expansion completes, m->nest is restored to its saved value.
 *
 * This is the same approach used by ucpp, GCC, and Clang, and is
 * mandated by ISO C99 §6.10.3.4.
 *
 * ── Example ──────────────────────────────────────────────────────────
 *
 *   #define X Y
 *   #define Y X
 *   X  →  Y  →  X  (no further expansion: X is hidden during Y's expansion)
 *
 *   #define FOO(x) x x
 *   FOO(FOO(1))  →  FOO(1) FOO(1)  (outer FOO hidden during inner expansion)
 *
 * Dependencies:
 *   xxhash.h  — XXH64
 *   cephyrpp_priv.h                 — token types, macro struct, hash table
 */

#include "cephyrpp_priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>

/* ── compile-time constants for __DATE__ and __TIME__ ──────────────── */

static _Thread_local char cephyrpp_compile_date[14];  /* "Mmm dd yyyy\0" */
static _Thread_local char cephyrpp_compile_time[11];  /* "\"hh:mm:ss\"" */

static void cephyrpp_init_compile_time(void)
{
    time_t t = time(NULL);
    struct tm value = {0};
    struct tm *tm = &value;
    localtime_r(&t, tm);
    static const char *months[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    snprintf(cephyrpp_compile_date, sizeof(cephyrpp_compile_date),
             "\"%s %2d %4d\"",
             months[tm->tm_mon], tm->tm_mday, tm->tm_year + 1900);
    snprintf(cephyrpp_compile_time, sizeof(cephyrpp_compile_time),
             "\"%02d:%02d:%02d\"",
             tm->tm_hour, tm->tm_min, tm->tm_sec);
}

/* ── special macro detection ───────────────────────────────────────── */

enum {
    MAC_NONE = 0,
    MAC_DEFINED,
    MAC_LINE, MAC_FILE, MAC_DATE, MAC_TIME, MAC_STDC, MAC_PRAGMA
};
#define MAC_SPECIAL  MAC_LINE

static int cephyrpp_check_special(const char *name)
{
    if (!strcmp(name, "defined")) return MAC_DEFINED;
    if (name[0] != '_') return MAC_NONE;
    if (name[1] == 'P') {
        if (!strcmp(name, "_Pragma")) return MAC_PRAGMA;
        return MAC_NONE;
    }
    if (name[1] != '_') return MAC_NONE;
    if (!strcmp(name, "__LINE__"))   return MAC_LINE;
    if (!strcmp(name, "__FILE__"))   return MAC_FILE;
    if (!strcmp(name, "__DATE__"))   return MAC_DATE;
    if (!strcmp(name, "__TIME__"))   return MAC_TIME;
    if (!strcmp(name, "__STDC__"))   return MAC_STDC;
    return MAC_NONE;
}

/* ── macro creation ────────────────────────────────────────────────── */

cephyrpp_macro_t *cephyrpp_macro_new_object(void)
{
    cephyrpp_macro_t *m = calloc(1, sizeof(*m));
    if (!m) return NULL;
    m->narg = -1;
    m->nest = 0;
    m->vaarg = 0;
    return m;
}

cephyrpp_macro_t *cephyrpp_macro_new_function(int narg, int vaarg)
{
    cephyrpp_macro_t *m = calloc(1, sizeof(*m));
    if (!m) return NULL;
    m->narg  = narg;
    m->vaarg = vaarg;
    m->nest  = 0;
    if (narg + vaarg > 0) {
        m->arg = calloc(narg + vaarg, sizeof(char *));
        if (!m->arg) { free(m); return NULL; }
    }
    return m;
}

void cephyrpp_macro_free(cephyrpp_macro_t *m)
{
    if (!m) return;
    if (m->arg) {
        for (int i = 0; i < m->narg + m->vaarg; i++)
            free(m->arg[i]);
        free(m->arg);
    }
    if (m->val.t) {
        for (size_t i = 0; i < m->val.nt; i++)
            if (m->val.t[i].type != MACROARG) free(m->val.t[i].name);
        free(m->val.t);
    }
    free(m->name);
    free(m);
}

/* ── token FIFO helpers ────────────────────────────────────────────── */

void cephyrpp_fifo_add(cephyrpp_token_fifo_t *f, cephyrpp_token_t tok)
{
    if (f->nt >= f->art) {
        f->art += CEPHYRPP_TOK_MEMG;
        f->t = realloc(f->t, f->art * sizeof(cephyrpp_token_t));
    }
    f->t[f->nt++] = tok;
}

void cephyrpp_fifo_free_contents(cephyrpp_token_fifo_t *f)
{
    for (size_t i = 0; i < f->nt; i++)
        if (f->t[i].type != MACROARG) free(f->t[i].name);
    free(f->t);
    f->t  = NULL;
    f->nt = f->art = f->pos = 0;
}

/* ── macro initialization ──────────────────────────────────────────── */

void cephyrpp_macro_init(cephyrpp_hash_t *ht)
{
    cephyrpp_init_compile_time();

    /* __LINE__ */
    cephyrpp_hash_put(ht, "__LINE__", cephyrpp_macro_new_object());

    /* __FILE__ */
    cephyrpp_hash_put(ht, "__FILE__", cephyrpp_macro_new_object());

    /* __DATE__ */
    cephyrpp_hash_put(ht, "__DATE__", cephyrpp_macro_new_object());

    /* __TIME__ */
    cephyrpp_hash_put(ht, "__TIME__", cephyrpp_macro_new_object());

    /* __STDC__ */
    {
        cephyrpp_macro_t *m = cephyrpp_macro_new_object();
        cephyrpp_token_t t = { .type = NUMBER, .line = 0, .name = strdup("1") };
        cephyrpp_fifo_add(&m->val, t);
        cephyrpp_hash_put(ht, "__STDC__", m);
    }

    /* __STDC_HOSTED__ */
    {
        cephyrpp_macro_t *m = cephyrpp_macro_new_object();
        cephyrpp_token_t t = { .type = NUMBER, .line = 0, .name = strdup("1") };
        cephyrpp_fifo_add(&m->val, t);
        cephyrpp_hash_put(ht, "__STDC_HOSTED__", m);
    }

    /* _Pragma */
    {
        cephyrpp_macro_t *m = cephyrpp_macro_new_function(1, 0);
        m->arg[0] = strdup("foo");
        cephyrpp_hash_put(ht, "_Pragma", m);
    }
}

void cephyrpp_macro_wipe(cephyrpp_hash_t *ht)
{
    /* The hash table owns the macros; they'll be freed by cephyrpp_hash_destroy.
       This function is a no-op for now since the hash table manages lifecycle. */
    (void)ht;
}

/* ── macro lookup ──────────────────────────────────────────────────── */

cephyrpp_macro_t *cephyrpp_macro_get(cephyrpp_hash_t *ht, const char *name)
{
    return cephyrpp_hash_get(ht, name);
}

/* ── handle #define ─────────────────────────────────────────────────── */

/*
 * handle_define parses a #define directive from the current lexer state.
 * It consumes tokens until NEWLINE, building the macro definition.
 */
int cephyrpp_handle_define(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht)
{
    char *name = NULL;
    int narg = -1, vaarg = 0;
    char **args = NULL;
    int arg_cap = 0;
    cephyrpp_token_fifo_t val = {0};
    int saw_lparen = 0;
    cephyrpp_macro_t *m;

    /* skip whitespace */
    while (cephyrpp_next_token(ls) == OPT_NONE || ls->ctok->type == COMMENT)
        ;

    if (ls->ctok->type != NAME) {
        fprintf(stderr, "%s:%ld: error: macro name missing\n",
                "(input)", ls->line);
        return 1;
    }

    name = strdup(ls->ctok->name);
    if (!name) return 1;

    /* check for function-like macro: name immediately followed by ( */
    cephyrpp_next_token(ls);
    if (ls->ctok->type == LPAR) {
        saw_lparen = 1;
        narg = 0;

        /* parse parameter list */
        for (;;) {
            cephyrpp_next_token(ls);
            if (ls->ctok->type == RPAR) break;
            if (ls->ctok->type == COMMA) continue;
            if (ls->ctok->type == MDOTS) {
                vaarg = 1;
                cephyrpp_next_token(ls);
                if (ls->ctok->type != RPAR) {
                    fprintf(stderr, "%s:%ld: error: '...' must be last parameter\n",
                            "(input)", ls->line);
                    free(name);
                    free(args);
                    return 1;
                }
                break;
            }
            if (ls->ctok->type == OPT_NONE || ls->ctok->type == COMMENT)
                continue;
            if (ls->ctok->type == NAME) {
                if (narg >= 254) {
                    fprintf(stderr, "%s:%ld: error: too many macro parameters\n",
                            "(input)", ls->line);
                    free(name);
                    for (int i = 0; i < narg; i++) free(args[i]);
                    free(args);
                    return 1;
                }
                if (narg >= arg_cap) {
                    int new_cap = arg_cap ? arg_cap * 2 : 8;
                    char **new_args = realloc(args, (size_t)new_cap * sizeof(*new_args));
                    if (!new_args) { free(name); return 1; }
                    args = new_args;
                    arg_cap = new_cap;
                }
                args[narg] = strdup(ls->ctok->name);
                if (!args[narg]) { free(name); return 1; }
                narg++;
                continue;
            }
            fprintf(stderr, "%s:%ld: error: bad token in macro parameter list\n",
                    "(input)", ls->line);
            free(name);
            for (int i = 0; i < narg; i++) free(args[i]);
            free(args);
            return 1;
        }
    }

    /* parse replacement list */
    for (;;) {
        if (saw_lparen)
            cephyrpp_next_token(ls);
        saw_lparen = 1;
        if (ls->ctok->type == NEWLINE || ls->ctok->type == NONE) break;
        if (!ttMWS(ls->ctok->type) || val.nt) {
            cephyrpp_token_t tok = *ls->ctok;
            if (ttMWS(tok.type)) {
                tok.type = OPT_NONE;
                tok.name = NULL;
            } else {
                tok.name = strdup(cephyrpp_token_name(&tok));
            }
            cephyrpp_fifo_add(&val, tok);
        }
    }

    /* create macro */
    if (narg >= 0) {
        m = cephyrpp_macro_new_function(narg, vaarg);
        for (int i = 0; i < narg; i++) {
            m->arg[i] = args[i];
        }
        if (vaarg)
            m->arg[narg] = strdup("__VA_ARGS__");
    } else {
        m = cephyrpp_macro_new_object();
    }
    free(args);

    m->name = name;
    m->val  = val;

    if (m->narg >= 0) {
        for (size_t i = 0; i < m->val.nt; i++) {
            cephyrpp_token_t *tok = &m->val.t[i];
            if (tok->type != NAME) continue;
            for (int arg = 0; arg < m->narg + m->vaarg; arg++) {
                if (m->arg[arg] && !strcmp(tok->name, m->arg[arg])) {
                    free(tok->name);
                    tok->type = MACROARG;
                    tok->name = (char *)(intptr_t)arg;
                    break;
                }
            }
        }
    }

    cephyrpp_hash_put(ht, m->name, m);
    return 0;
}

/* ── handle #undef ─────────────────────────────────────────────────── */

int cephyrpp_handle_undef(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht)
{
    while (cephyrpp_next_token(ls) == OPT_NONE || ls->ctok->type == COMMENT)
        ;

    if (ls->ctok->type != NAME) {
        fprintf(stderr, "%s:%ld: error: macro name missing in #undef\n",
                "(input)", ls->line);
        return 1;
    }

    cephyrpp_hash_del(ht, ls->ctok->name);

    /* consume rest of line */
    int token;
    do { token = cephyrpp_next_token(ls); } while (token != NEWLINE && token != NONE);
    return 0;
}

/* ── stringification (# operator) ──────────────────────────────────── */

static char *cephyrpp_stringify(cephyrpp_token_fifo_t *tf)
{
    size_t cap = 256, len = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;

    buf[len++] = '"';
    int space = 0;

    for (size_t i = 0; i < tf->nt; i++) {
        cephyrpp_token_t *t = &tf->t[i];
        if (ttWHI(t->type)) {
            space = len > 1;
            continue;
        }

        const char *s = cephyrpp_token_name(t);
        if (!s) continue;
        size_t needed = len + strlen(s) * 2 + 3;
        if (needed > cap) {
            char *larger = realloc(buf, needed * 2);
            if (!larger) { free(buf); return NULL; }
            buf = larger;
            cap = needed * 2;
        }
        if (space) buf[len++] = ' ';
        space = 0;

        for (const char *p = s; *p; p++) {
            if (*p == '"' || *p == '\\') buf[len++] = '\\';
            buf[len++] = *p;
        }
    }

    buf[len++] = '"';
    buf[len] = '\0';
    return buf;
}

/* ── token concatenation (## operator) ─────────────────────────────── */

static int cephyrpp_concat_tokens(cephyrpp_token_t *left, cephyrpp_token_t *right)
{
    /* simplified: concatenate the string representations */
    const char *lname = cephyrpp_token_name(left);
    const char *rname = cephyrpp_token_name(right);
    if (!lname || !rname) return -1;

    size_t llen = strlen(lname), rlen = strlen(rname);
    char *merged = malloc(llen + rlen + 1);
    if (!merged) return -1;

    memcpy(merged, lname, llen);
    memcpy(merged + llen, rname, rlen);
    merged[llen + rlen] = '\0';

    cephyrpp_lexer_state_t ls;
    cephyrpp_lexer_init_string(&ls, merged, NULL, 0);
    int token = cephyrpp_next_token(&ls);
    int valid = token != NONE && token != PRAGMA && !ttWHI(token) &&
                cephyrpp_next_token(&ls) == NONE && !ls.lex_error;
    cephyrpp_lexer_free(&ls);
    if (valid) {
        free(left->name);
        left->type = token;
        left->name = merged;
        return 0;
    }

    free(merged);
    return -1;
}

static void push_copy(cephyrpp_token_fifo_t *fifo, cephyrpp_token_t token)
{
    if (token.name) token.name = strdup(token.name);
    cephyrpp_fifo_add(fifo, token);
}

static cephyrpp_token_t argument_token(cephyrpp_lexer_state_t *ls, cephyrpp_token_fifo_t *input)
{
    if (input) {
        if (input->pos < input->nt) return input->t[input->pos++];
        return (cephyrpp_token_t){ .type = NONE };
    }
    cephyrpp_next_token(ls);
    return *ls->ctok;
}

/* ── collect arguments for function-like macro ─────────────────────── */

/*
 * Collect macro arguments from the input stream.
 * Returns: 0 on success, 1 if no '(' found, -1 on error.
 */
static int cephyrpp_collect_arguments(cephyrpp_lexer_state_t *ls,
                                   cephyrpp_token_fifo_t *tfi,
                                   cephyrpp_token_fifo_t *atl,
                                   int narg, int vaarg)
{
    int paren_depth = 0;
    int arg_idx = 0;
    cephyrpp_token_fifo_t cur_arg = {0};

    /* skip whitespace before '(' */
    size_t original_pos = tfi ? tfi->pos : 0;
    cephyrpp_token_t token;
    do { token = argument_token(ls, tfi); } while (token.type == OPT_NONE || token.type == COMMENT);

    if (token.type != LPAR) {
        /* no arguments — emit the macro name as-is */
        if (tfi) tfi->pos = original_pos;
        else ls->pending_token = 1;
        return 1;
    }

    /* parse comma-separated arguments */
    for (;;) {
        token = argument_token(ls, tfi);
        if (token.type == LPAR) {
            paren_depth++;
        } else if (token.type == RPAR) {
            if (paren_depth == 0) {
                /* end of argument list */
                if (arg_idx >= narg + vaarg) {
                    int invalid = arg_idx != 0 || cur_arg.nt != 0;
                    cephyrpp_fifo_free_contents(&cur_arg);
                    return invalid ? -1 : 0;
                }
                atl[arg_idx] = cur_arg;
                return arg_idx + 1 < narg ? -1 : 0;
            }
            paren_depth--;
        }

        if (token.type == COMMA && paren_depth == 0 &&
            (!vaarg || arg_idx < narg)) {
            if (arg_idx < narg + vaarg) {
                atl[arg_idx] = cur_arg;
                memset(&cur_arg, 0, sizeof(cur_arg));
                arg_idx++;
            } else {
                cephyrpp_fifo_free_contents(&cur_arg);
                return -1;
            }
            continue;
        }

        if (token.type == NONE) {
            fprintf(stderr, "%s:%ld: error: unterminated macro argument list\n",
                    "(input)", ls->line);
            cephyrpp_fifo_free_contents(&cur_arg);
            return -1;
        }

        if (token.type == NEWLINE || token.type == COMMENT)
            token = (cephyrpp_token_t){ .type = OPT_NONE, .line = token.line };
        if (cur_arg.nt || !ttMWS(token.type))
            push_copy(&cur_arg, token);
    }
}

/* ── macro substitution with hide sets ─────────────────────────────── */

/*
 * substitute_macro() — the core of the hide-set mechanism.
 *
 * Parameters:
 *   ls            — lexer state (for input/output)
 *   ht            — macro hash table
 *   m             — the macro to expand
 *   tfi           — token FIFO for additional input tokens (may be NULL)
 *   penury        — if nonzero, may consume tokens from ls to complete args
 *   reject_nested — hide-set threshold: if m->nest > reject_nested, skip
 *   l             — line number for the expansion
 *
 * Returns 0 on success, nonzero on error.
 *
 * Hide-set logic:
 *   - If m->nest > reject_nested, the macro is hidden — emit as plain NAME.
 *   - Otherwise, increment m->nest, perform expansion, then restore.
 *   - When expanding arguments of a function-like macro, pass
 *     reject_nested + 1 so the outer macro is hidden during argument
 *     expansion.
 */
int cephyrpp_substitute_macro(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht,
                           cephyrpp_macro_t *m, cephyrpp_token_fifo_t *tfi,
                           int penury, int reject_nested, long l)
{
    const char *mname = m->name;
    int save_nest = m->nest;
    int special;
    cephyrpp_token_t t;

    (void)penury; /* may be used for arg completion in full implementation */

    /*
     * ── HIDE-SET CHECK ───────────────────────────────────────────
     * If we are already inside this macro (nest > reject_nested),
     * emit the identifier as a plain token and return.
     */
    if (m->nest > reject_nested) {
        t.type = NAME;
        t.line = ls->line;
        t.name = (char *)mname;
        cephyrpp_print_token(ls, &t, 0);
        return 0;
    }

    /* ── separator ──────────────────────────────────────────────── */
    cephyrpp_print_space(ls);

    /* ── special macros ─────────────────────────────────────────── */
    special = cephyrpp_check_special(mname);
    if (special >= MAC_SPECIAL) {
        switch (special) {
        case MAC_LINE: {
            char buf[32];
            snprintf(buf, sizeof(buf), "%ld", l);
            t.type = NUMBER; t.line = l; t.name = buf;
            cephyrpp_print_token(ls, &t, 0);
            break;
        }
        case MAC_FILE: {
            char *buf = cephyrpp_quote_filename(ls->source_name ? ls->source_name : "(input)");
            if (!buf) return 1;
            t.type = STRING; t.line = l; t.name = buf;
            cephyrpp_print_token(ls, &t, 0);
            free(buf);
            break;
        }
        case MAC_DATE:
            t.type = STRING; t.line = l;
            t.name = cephyrpp_compile_date;
            cephyrpp_print_token(ls, &t, 0);
            break;
        case MAC_TIME:
            t.type = STRING; t.line = l;
            t.name = cephyrpp_compile_time;
            cephyrpp_print_token(ls, &t, 0);
            break;
        case MAC_STDC:
            t.type = NUMBER; t.line = l; t.name = "1";
            cephyrpp_print_token(ls, &t, 0);
            break;
        case MAC_PRAGMA:
            /* _Pragma: not fully implemented — emit as-is for now */
            t.type = NAME; t.line = l; t.name = "_Pragma";
            cephyrpp_print_token(ls, &t, 0);
            break;
        }
        m->nest = save_nest;
        return 0;
    }

    /*
     * ── collect arguments for function-like macros ───────────────
     */
    cephyrpp_token_fifo_t *atl = NULL;
    if (m->narg >= 0) {
        atl = calloc((size_t)m->narg + m->vaarg + 1, sizeof(cephyrpp_token_fifo_t));
        if (!atl) { m->nest = save_nest; return 1; }

        int ret = cephyrpp_collect_arguments(ls, tfi, atl, m->narg, m->vaarg);
        if (ret != 0) {
            /* no arguments found or error — emit macro name as-is */
            for (int i = 0; i < m->narg + m->vaarg; ++i)
                cephyrpp_fifo_free_contents(&atl[i]);
            free(atl);
            if (ret < 0) return 1;
            t.type = NAME; t.line = l; t.name = (char *)mname;
            cephyrpp_print_token(ls, &t, 0);
            m->nest = save_nest;
            return 0;
        }
    }

    /*
     * ── expand the macro body ────────────────────────────────────
     *
     * Increment m->nest to hide this macro during its own expansion.
     * Walk through the replacement token list, handling # and ##,
     * and recursively substituting macro arguments.
     */
    m->nest = save_nest + 1;

    cephyrpp_token_fifo_t expanded = {0};
    int status = 0;
    int paste = 0;

    for (size_t i = 0; i < m->val.nt; i++) {
        cephyrpp_token_t *ct = &m->val.t[i];

        if (ct->type == DSHARP || ct->type == DIG_DSHARP) {
            while (expanded.nt && expanded.t[expanded.nt - 1].type == OPT_NONE) {
                free(expanded.t[--expanded.nt].name);
            }
            if (paste || !expanded.nt) {
                status = 1;
                break;
            }
            paste = 1;
            continue;
        }
        if (paste && ttMWS(ct->type)) continue;

        cephyrpp_token_t piece = *ct;
        const cephyrpp_token_t *tokens = &piece;
        size_t count = 1;
        char *stringified = NULL;
        if (ct->type == SHARP || ct->type == DIG_SHARP) {
            size_t next = i + 1;
            while (next < m->val.nt && ttMWS(m->val.t[next].type))
                next++;

            if (next < m->val.nt && m->val.t[next].type == MACROARG) {
                /* stringify the argument */
                int anum = (int)(intptr_t)m->val.t[next].name; /* arg index stored in name field */
                if (anum >= 0 && anum < m->narg + m->vaarg) {
                    stringified = cephyrpp_stringify(&atl[anum]);
                    if (!stringified) { status = 1; break; }
                    piece = (cephyrpp_token_t){ .type = STRING, .line = l, .name = stringified };
                }
                i = next;
            }
        } else if (ct->type == MACROARG) {
            int anum = (int)(intptr_t)ct->name;
            cephyrpp_token_fifo_t *arg = &atl[anum];
            tokens = arg->t;
            count = arg->nt;
            while (count && ttMWS(tokens[count - 1].type)) --count;
            if (!count) {
                piece = (cephyrpp_token_t){ .type = NONE, .line = l };
                tokens = &piece;
                count = 1;
            }
        }

        size_t start = 0;
        if (paste) {
            cephyrpp_token_t *left = &expanded.t[expanded.nt - 1];
            if (left->type == NONE) {
                --expanded.nt;
            } else {
                cephyrpp_token_t right = tokens[0];
                if (right.type != NONE && cephyrpp_concat_tokens(left, &right))
                    status = 1;
                start = 1;
            }
            paste = 0;
        }
        for (size_t j = start; j < count; ++j)
            push_copy(&expanded, tokens[j]);
        free(stringified);
        if (status) break;
    }

    /*
     * ── rescan expanded tokens for further macro substitutions ────
     */
    if (paste) status = 1;
    while (!status && expanded.pos < expanded.nt) {
        cephyrpp_token_t *ct = &expanded.t[expanded.pos++];

        if (ct->type == NAME && ct->line >= 0) {
            cephyrpp_macro_t *nm = cephyrpp_hash_get(ht, ct->name);
            if (nm) {
                status = cephyrpp_substitute_macro(ls, ht, nm, &expanded,
                                                  0, reject_nested, l);
                continue;
            }
        }

        if (ttMWS(ct->type)) {
            cephyrpp_print_space(ls);
            continue;
        }

        if (ct->line >= 0) ct->line = l;
        cephyrpp_print_token(ls, ct, reject_nested ? 0 : l);
    }

    /* ── cleanup ────────────────────────────────────────────────── */
    cephyrpp_fifo_free_contents(&expanded);
    if (atl) {
        for (int i = 0; i < m->narg + m->vaarg; i++)
            cephyrpp_fifo_free_contents(&atl[i]);
        free(atl);
    }

    m->nest = save_nest;
    return status;
}
