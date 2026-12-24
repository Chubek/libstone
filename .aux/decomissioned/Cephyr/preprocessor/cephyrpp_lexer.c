/*
 * cephyrpp_lexer.c — C Preprocessor Lexer
 * =====================================
 *
 * Tokenizes C source into preprocessor tokens.
 * combinators for directive-level parsing (handle_define body,
 * #if expressions), while the core character-level tokenizer is
 * a hand-written DFA for efficiency and correctness.
 *
 * Dependencies:
 *   cephyrpp_priv.h           — token types and lexer state
 */

#include "cephyrpp_priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>

/* ── operator name table (must match token enum order) ─────────────── */

static const char *op_names[] = {
    [SLASH]    = "/",   [ASSLASH]  = "/=",
    [MINUS]    = "-",   [MMINUS]   = "--",   [ASMINUS] = "-=", [ARROW] = "->",
    [PLUS]     = "+",   [PPLUS]    = "++",   [ASPLUS]  = "+=",
    [LT]       = "<",   [LEQ]      = "<=",   [LSH]     = "<<",  [ASLSH] = "<<=",
    [GT]       = ">",   [GEQ]      = ">=",   [RSH]     = ">>",  [ASRSH] = ">>=",
    [ASGN]     = "=",   [SAME]     = "==",
    [NOT]      = "~",   [NEQ]      = "!=",
    [AND]      = "&",   [LAND]     = "&&",   [ASAND]   = "&=",
    [OR]       = "|",   [LOR]      = "||",   [ASOR]    = "|=",
    [PCT]      = "%",   [ASPCT]    = "%=",
    [STAR]     = "*",   [ASSTAR]   = "*=",
    [CIRC]     = "^",   [ASCIRC]   = "^=",
    [LNOT]     = "!",
    [LBRA]     = "{",   [RBRA]     = "}",
    [LBRK]     = "[",   [RBRK]     = "]",
    [LPAR]     = "(",   [RPAR]     = ")",
    [COMMA]    = ",",   [QUEST]    = "?",
    [SEMIC]    = ";",   [COLON]    = ":",
    [DOT]      = ".",   [MDOTS]    = "...",
    [SHARP]    = "#",   [DSHARP]   = "##",
    [DIG_LBRK] = "<:",  [DIG_RBRK] = ":>",
    [DIG_LBRA] = "<%",  [DIG_RBRA] = "%>",
    [DIG_SHARP] = "%:", [DIG_DSHARP] = "%:%:",
};

/* ── public: token name ────────────────────────────────────────────── */

const char *cephyrpp_token_name(cephyrpp_token_t *tok)
{
    if (!tok) return "<null>";
    switch (tok->type) {
    case NONE:     return "(whitespace)";
    case NEWLINE:  return "(newline)";
    case COMMENT:  return tok->name;
    case NUMBER:   return tok->name;
    case NAME:     return tok->name;
    case STRING:   return tok->name;
    case CHAR:     return tok->name;
    case OPT_NONE: return "(opt-space)";
    case MACROARG: return "(macro-arg)";
    case PRAGMA:   return tok->name ? tok->name : "(pragma)";
    case CONTEXT:  return tok->name ? tok->name : "(context)";
    default:
        if (tok->type >= SLASH && tok->type <= DIG_DSHARP)
            return op_names[tok->type];
        return "(unknown)";
    }
}

/* ── internal: buffer management ───────────────────────────────────── */

static int cephyrpp_fill_buffer(cephyrpp_lexer_state_t *ls)
{
    size_t n;

    if (ls->from_string) {
        if (!ls->input_string || !*ls->input_string) return 0;
        /* copy remaining string into buffer */
        n = strlen(ls->input_string);
        if (n > CEPHYRPP_INPUT_BUF) n = CEPHYRPP_INPUT_BUF;
        memcpy(ls->input_buf, ls->input_string, n);
        ls->input_string += n;
        ls->ebuf = n;
        ls->pbuf = 0;
        return 1;
    }

    if (!ls->input) return 0;
    n = fread(ls->input_buf, 1, CEPHYRPP_INPUT_BUF, ls->input);
    ls->ebuf = n;
    ls->pbuf = 0;
    return n > 0;
}

static int cephyrpp_read_char(cephyrpp_lexer_state_t *ls)
{
    if (ls->nlka > 0) {
        int c = ls->lka[0];
        if (ls->nlka == 2) ls->lka[0] = ls->lka[1];
        ls->nlka--;
        return c;
    }
    if (ls->pbuf >= ls->ebuf) {
        if (!cephyrpp_fill_buffer(ls)) return EOF;
    }
    return (unsigned char)ls->input_buf[ls->pbuf++];
}

static void cephyrpp_unread_char(cephyrpp_lexer_state_t *ls, int c)
{
    if (ls->nlka < 2) {
        if (ls->nlka == 0) {
            ls->lka[0] = c;
        } else {
            ls->lka[1] = ls->lka[0];
            ls->lka[0] = c;
        }
        ls->nlka++;
    }
}

/* ── internal: token output ────────────────────────────────────────── */

static void cephyrpp_emit_token(cephyrpp_lexer_state_t *ls, cephyrpp_token_t *tok)
{
    cephyrpp_token_fifo_t *of = ls->output_fifo;

    if (of->nt >= of->art) {
        of->art += CEPHYRPP_TOK_MEMG;
        of->t = realloc(of->t, of->art * sizeof(cephyrpp_token_t));
    }
    of->t[of->nt++] = *tok;
}

void cephyrpp_print_token(cephyrpp_lexer_state_t *ls, cephyrpp_token_t *tok, long line)
{
    cephyrpp_token_t out = *tok;
    if (line > 0) out.line = line;
    if (out.name) out.name = strdup(out.name);
    cephyrpp_emit_token(ls, &out);
}

void cephyrpp_print_space(cephyrpp_lexer_state_t *ls)
{
    cephyrpp_token_fifo_t *of = ls->output_fifo;
    if (of->nt > 0) {
        cephyrpp_token_t *last = &of->t[of->nt - 1];
        if (last->type != NONE && last->type != OPT_NONE) {
            cephyrpp_token_t sp = { .type = NONE, .line = ls->line, .name = NULL };
            cephyrpp_emit_token(ls, &sp);
        }
    }
}

/* ── internal: token builder ───────────────────────────────────────── */

#define TOK_BUF_SZ 256

typedef struct {
    char  buf[TOK_BUF_SZ];
    int   len;
    long  line;
} tok_builder_t;

static void tok_start(tok_builder_t *tb, long line)
{
    tb->len  = 0;
    tb->line = line;
}

static void tok_add(tok_builder_t *tb, int c)
{
    if (tb->len < TOK_BUF_SZ - 1)
        tb->buf[tb->len++] = (char)c;
}

static void tok_add_str(tok_builder_t *tb, const char *s)
{
    while (*s && tb->len < TOK_BUF_SZ - 1)
        tb->buf[tb->len++] = *s++;
}

static char *tok_strdup(tok_builder_t *tb)
{
    tb->buf[tb->len] = '\0';
    return strdup(tb->buf);
}

static cephyrpp_token_t tok_make(cephyrpp_lexer_state_t *ls, tok_builder_t *tb, int type)
{
    cephyrpp_token_t t;
    t.type = type;
    t.line = tb->line;
    t.name = tok_strdup(tb);
    cephyrpp_throw_away(ls, t.name);
    return t;
}

/* ── internal: string literal lexing ───────────────────────────────── */

static int cephyrpp_lex_string(cephyrpp_lexer_state_t *ls, tok_builder_t *tb,
                             int quote, int *token_type)
{
    tok_add(tb, quote);
    for (;;) {
        int c = cephyrpp_read_char(ls);
        if (c == EOF || c == '\n') {
            *token_type = (quote == '"') ? STRING : CHAR;
            cephyrpp_unread_char(ls, c);
            return 1;
        }
        tok_add(tb, c);
        if (c == '\\') {
            int n = cephyrpp_read_char(ls);
            if (n != EOF) tok_add(tb, n);
            continue;
        }
        if (c == quote) {
            *token_type = (quote == '"') ? STRING : CHAR;
            return 0;
        }
    }
}

/* ── internal: comment lexing ──────────────────────────────────────── */

static int cephyrpp_lex_comment(cephyrpp_lexer_state_t *ls, tok_builder_t *tb,
                             int cpp_comments)
{
    int c = cephyrpp_read_char(ls);
    if (c == '/') {
        /* C++ line comment */
        if (!cpp_comments) {
            cephyrpp_unread_char(ls, c);
            return 0; /* treat as two separate slashes */
        }
        tok_add(tb, '/');
        tok_add(tb, '/');
        for (;;) {
            c = cephyrpp_read_char(ls);
            if (c == EOF || c == '\n') {
                cephyrpp_unread_char(ls, c);
                return 1;
            }
            tok_add(tb, c);
        }
    } else if (c == '*') {
        /* C block comment */
        tok_add(tb, '/');
        tok_add(tb, '*');
        for (;;) {
            c = cephyrpp_read_char(ls);
            if (c == EOF) {
                ls->lex_error = 1;
                return 1;
            }
            if (c == '\n') ++ls->line;
            tok_add(tb, c);
            if (c == '*') {
                c = cephyrpp_read_char(ls);
                if (c == '/') {
                    tok_add(tb, '/');
                    return 1;
                }
                if (c != EOF) cephyrpp_unread_char(ls, c);
            }
        }
    } else {
        cephyrpp_unread_char(ls, c);
        return 0;
    }
}

/* ── internal: number lexing ───────────────────────────────────────── */

static int cephyrpp_lex_number(cephyrpp_lexer_state_t *ls, tok_builder_t *tb, int c)
{
    int previous;
    do {
        tok_add(tb, c);
        previous = c;
        c = cephyrpp_read_char(ls);
    } while (isalnum(c) || c == '_' || c == '.' ||
             ((c == '+' || c == '-') && strchr("eEpP", previous)));
    cephyrpp_unread_char(ls, c);
    return 1;
}

/* ── internal: identifier lexing ───────────────────────────────────── */

static int cephyrpp_lex_ident(cephyrpp_lexer_state_t *ls, tok_builder_t *tb, int c)
{
    tok_add(tb, c);
    for (;;) {
        c = cephyrpp_read_char(ls);
        if (isalnum(c) || c == '_') {
            tok_add(tb, c);
        } else if (c == '\\') {
            /* universal character name */
            int n = cephyrpp_read_char(ls);
            if (n == 'u' || n == 'U') {
                tok_add(tb, '\\');
                tok_add(tb, n);
            } else {
                cephyrpp_unread_char(ls, n);
                cephyrpp_unread_char(ls, c);
                break;
            }
        } else {
            cephyrpp_unread_char(ls, c);
            break;
        }
    }
    return 1;
}

/* ── internal: trigraph handling ───────────────────────────────────── */

static int cephyrpp_check_trigraph(cephyrpp_lexer_state_t *ls, int c1, int c2)
{
    if (c1 != '?') return c2;
    switch (c2) {
    case '=':  return '#';
    case '(':  return '[';
    case '/':  return '\\';
    case ')':  return ']';
    case '\'': return '^';
    case '<':  return '{';
    case '!':  return '|';
    case '>':  return '}';
    case '-':  return '~';
    default:   return c2;
    }
}

/* ── public: next_token ────────────────────────────────────────────── */

int cephyrpp_next_token(cephyrpp_lexer_state_t *ls)
{
    tok_builder_t tb;
    int c;

    if (ls->pending_token) {
        ls->pending_token = 0;
        return ls->ctok->type;
    }

    for (;;) {
        c = cephyrpp_read_char(ls);
        if (c == EOF) {
            ls->ctok->type = NONE;
            ls->ctok->line = ls->line;
            ls->ctok->name = NULL;
            return NONE;
        }

        tok_start(&tb, ls->line);

        /* newline */
        if (c == '\n') {
            ls->line++;
            ls->ctok->type = NEWLINE;
            ls->ctok->line = tb.line;
            ls->ctok->name = NULL;
            return NEWLINE;
        }
        if (c == '\r') {
            int n = cephyrpp_read_char(ls);
            if (n != '\n') cephyrpp_unread_char(ls, n);
            ls->line++;
            ls->ctok->type = NEWLINE;
            ls->ctok->line = tb.line;
            ls->ctok->name = NULL;
            return NEWLINE;
        }

        /* whitespace */
        if (c == ' ' || c == '\t' || c == '\v' || c == '\f') {
            tok_add(&tb, c);
            while ((c = cephyrpp_read_char(ls)) == ' ' || c == '\t'
                   || c == '\v' || c == '\f')
                tok_add(&tb, c);
            cephyrpp_unread_char(ls, c);
            ls->ctok->type = OPT_NONE;
            ls->ctok->line = tb.line;
            ls->ctok->name = NULL;
            return OPT_NONE;
        }

        /* line continuation */
        if (c == '\\') {
            int n = cephyrpp_read_char(ls);
            if (n == '\n') { ls->line++; continue; }
            if (n == '\r') {
                n = cephyrpp_read_char(ls);
                if (n != '\n') cephyrpp_unread_char(ls, n);
                ls->line++;
                continue;
            }
            cephyrpp_unread_char(ls, n);
            /* fall through to operator handling */
        }

        /* trigraph */
        if ((ls->flags & CEPHYRPP_F_HANDLE_TRIGRAPHS) && c == '?') {
            int n = cephyrpp_read_char(ls);
            if (n == '?') {
                int m = cephyrpp_read_char(ls);
                int r = cephyrpp_check_trigraph(ls, '?', m);
                if (r != m) { c = r; goto trigraph_done; }
                cephyrpp_unread_char(ls, m);
            }
            cephyrpp_unread_char(ls, n);
        }
    trigraph_done:

        /* string / char literal */
        if (c == '"' || c == '\'') {
            int tt;
            ls->lex_error |= cephyrpp_lex_string(ls, &tb, c, &tt);
            *ls->ctok = tok_make(ls, &tb, tt);
            return tt;
        }

        /* 'L' prefix for wide strings/chars */
        if (c == 'L') {
            int n = cephyrpp_read_char(ls);
            if (n == '"' || n == '\'') {
                tok_add(&tb, 'L');
                int tt;
                ls->lex_error |= cephyrpp_lex_string(ls, &tb, n, &tt);
                *ls->ctok = tok_make(ls, &tb, tt);
                return tt;
            }
            cephyrpp_unread_char(ls, n);
            cephyrpp_lex_ident(ls, &tb, c);
            *ls->ctok = tok_make(ls, &tb, NAME);
            return NAME;
        }

        /* comment */
        if (c == '/') {
            if (cephyrpp_lex_comment(ls, &tb,
                    (ls->flags & CEPHYRPP_F_CPLUSPLUS_COMMENTS) != 0)) {
                *ls->ctok = tok_make(ls, &tb, COMMENT);
                return COMMENT;
            }
            /* it was a single slash — fall through */
        }

        /* numbers */
        if (isdigit(c)) {
            cephyrpp_lex_number(ls, &tb, c);
            *ls->ctok = tok_make(ls, &tb, NUMBER);
            return NUMBER;
        }
        if (c == '.') {
            int n = cephyrpp_read_char(ls);
            cephyrpp_unread_char(ls, n);
            if (isdigit(n)) {
                cephyrpp_lex_number(ls, &tb, c);
                *ls->ctok = tok_make(ls, &tb, NUMBER);
                return NUMBER;
            }
        }

        /* identifiers */
        if (isalpha(c) || c == '_') {
            cephyrpp_lex_ident(ls, &tb, c);
            *ls->ctok = tok_make(ls, &tb, NAME);
            return NAME;
        }

        /* operators and punctuation */
        {
            int n = cephyrpp_read_char(ls);
            int m = cephyrpp_read_char(ls);

            /* three-char operators */
            if (c == '<' && n == '<' && m == '=') { ls->ctok->type = ASLSH; goto op_done; }
            if (c == '>' && n == '>' && m == '=') { ls->ctok->type = ASRSH; goto op_done; }
            if (c == '.' && n == '.' && m == '.') { ls->ctok->type = MDOTS; goto op_done; }

            /* two-char operators */
            cephyrpp_unread_char(ls, m);
            if (c == '/' && n == '=') { ls->ctok->type = ASSLASH; goto op_done; }
            if (c == '-' && n == '-') { ls->ctok->type = MMINUS; goto op_done; }
            if (c == '-' && n == '=') { ls->ctok->type = ASMINUS; goto op_done; }
            if (c == '-' && n == '>') { ls->ctok->type = ARROW; goto op_done; }
            if (c == '+' && n == '+') { ls->ctok->type = PPLUS; goto op_done; }
            if (c == '+' && n == '=') { ls->ctok->type = ASPLUS; goto op_done; }
            if (c == '<' && n == '=') { ls->ctok->type = LEQ; goto op_done; }
            if (c == '<' && n == '<') { ls->ctok->type = LSH; goto op_done; }
            if (c == '<' && n == ':') { ls->ctok->type = DIG_LBRK; goto op_done; }
            if (c == '<' && n == '%') { ls->ctok->type = DIG_LBRA; goto op_done; }
            if (c == '>' && n == '=') { ls->ctok->type = GEQ; goto op_done; }
            if (c == '>' && n == '>') { ls->ctok->type = RSH; goto op_done; }
            if (c == '=' && n == '=') { ls->ctok->type = SAME; goto op_done; }
            if (c == '!' && n == '=') { ls->ctok->type = NEQ; goto op_done; }
            if (c == '&' && n == '&') { ls->ctok->type = LAND; goto op_done; }
            if (c == '&' && n == '=') { ls->ctok->type = ASAND; goto op_done; }
            if (c == '|' && n == '|') { ls->ctok->type = LOR; goto op_done; }
            if (c == '|' && n == '=') { ls->ctok->type = ASOR; goto op_done; }
            if (c == '%' && n == '=') { ls->ctok->type = ASPCT; goto op_done; }
            if (c == '%' && n == '>') { ls->ctok->type = DIG_RBRA; goto op_done; }
            if (c == '%' && n == ':') {
                m = cephyrpp_read_char(ls);
                if (m == '%') {
                    n = cephyrpp_read_char(ls);
                    if (n == ':') { ls->ctok->type = DIG_DSHARP; goto op_done; }
                    cephyrpp_unread_char(ls, n);
                    cephyrpp_unread_char(ls, m);
                } else {
                    cephyrpp_unread_char(ls, m);
                }
                ls->ctok->type = DIG_SHARP; goto op_done;
            }
            if (c == '*' && n == '=') { ls->ctok->type = ASSTAR; goto op_done; }
            if (c == '^' && n == '=') { ls->ctok->type = ASCIRC; goto op_done; }
            if (c == '#' && n == '#') { ls->ctok->type = DSHARP; goto op_done; }
            if (c == ':' && n == '>') { ls->ctok->type = DIG_RBRK; goto op_done; }

            /* single-char operators */
            cephyrpp_unread_char(ls, n);
            switch (c) {
            case '/':  ls->ctok->type = SLASH;  break;
            case '-':  ls->ctok->type = MINUS;  break;
            case '+':  ls->ctok->type = PLUS;   break;
            case '<':  ls->ctok->type = LT;     break;
            case '>':  ls->ctok->type = GT;     break;
            case '=':  ls->ctok->type = ASGN;   break;
            case '~':  ls->ctok->type = NOT;    break;
            case '&':  ls->ctok->type = AND;    break;
            case '|':  ls->ctok->type = OR;     break;
            case '%':  ls->ctok->type = PCT;    break;
            case '*':  ls->ctok->type = STAR;   break;
            case '^':  ls->ctok->type = CIRC;   break;
            case '!':  ls->ctok->type = LNOT;   break;
            case '{':  ls->ctok->type = LBRA;   break;
            case '}':  ls->ctok->type = RBRA;   break;
            case '[':  ls->ctok->type = LBRK;   break;
            case ']':  ls->ctok->type = RBRK;   break;
            case '(':  ls->ctok->type = LPAR;   break;
            case ')':  ls->ctok->type = RPAR;   break;
            case ',':  ls->ctok->type = COMMA;  break;
            case '?':  ls->ctok->type = QUEST;  break;
            case ';':  ls->ctok->type = SEMIC;  break;
            case ':':  ls->ctok->type = COLON;  break;
            case '.':  ls->ctok->type = DOT;    break;
            case '#':  ls->ctok->type = SHARP;  break;
            default:
                tok_add(&tb, c);
                *ls->ctok = tok_make(ls, &tb, PRAGMA);
                return PRAGMA;
            }
        op_done:
            ls->ctok->line = tb.line;
            ls->ctok->name = NULL;
            return ls->ctok->type;
        }
    }
}

/* ── public: initialization / cleanup ──────────────────────────────── */

void cephyrpp_lexer_init(cephyrpp_lexer_state_t *ls, FILE *input, FILE *output,
                      unsigned long flags)
{
    memset(ls, 0, sizeof(*ls));
    ls->input    = input;
    ls->output   = output;
    ls->flags    = flags;
    ls->line     = 1;
    ls->input_buf = malloc(CEPHYRPP_INPUT_BUF);
    ls->ctok      = calloc(1, sizeof(cephyrpp_token_t));

    ls->output_fifo = calloc(1, sizeof(cephyrpp_token_fifo_t));
    ls->toplevel_of = ls->output_fifo;
}

void cephyrpp_lexer_init_string(cephyrpp_lexer_state_t *ls, const char *source,
                             FILE *output, unsigned long flags)
{
    cephyrpp_lexer_init(ls, NULL, output, flags);
    ls->input_string = (char *)source;
    ls->from_string  = 1;
}

void cephyrpp_lexer_free(cephyrpp_lexer_state_t *ls)
{
    if (!ls) return;
    free(ls->input_buf);
    free(ls->ctok);
    if (ls->output_fifo) {
        for (size_t i = 0; i < ls->output_fifo->nt; i++)
            free(ls->output_fifo->t[i].name);
        free(ls->output_fifo->t);
        free(ls->output_fifo);
    }
    if (ls->gf.garbage) {
        for (size_t i = 0; i < ls->gf.ngarb; i++)
            free(ls->gf.garbage[i]);
        free(ls->gf.garbage);
    }
    if (ls->inc_names) {
        for (size_t i = 0; i < ls->inc_depth; i++)
            free(ls->inc_names[i]);
        free(ls->inc_names);
        free(ls->inc_lines);
    }
    free(ls->source_name);
    for (size_t i = 0; i < ls->once_count; i++)
        free(ls->once_names[i]);
    free(ls->once_names);
}

/* ── public: garbage collection ────────────────────────────────────── */

void cephyrpp_throw_away(cephyrpp_lexer_state_t *ls, char *s)
{
    if (!ls || !s) return;
    if (ls->gf.ngarb >= ls->gf.memgarb) {
        ls->gf.memgarb += 32;
        ls->gf.garbage = realloc(ls->gf.garbage,
                                 ls->gf.memgarb * sizeof(char *));
    }
    ls->gf.garbage[ls->gf.ngarb++] = s;
}

void cephyrpp_garbage_collect(cephyrpp_lexer_state_t *ls)
{
    if (!ls) return;
    for (size_t i = 0; i < ls->gf.ngarb; i++)
        free(ls->gf.garbage[i]);
    ls->gf.ngarb = 0;
}
