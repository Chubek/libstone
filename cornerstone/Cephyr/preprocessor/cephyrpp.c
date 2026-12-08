/*
 * cephyrpp.c — CephyrPP Preprocessor Driver
 * ====================================
 *
 * Main preprocessing loop.  Reads tokens from the lexer, handles
 * directives (#define, #include, #if, etc.), and performs macro
 * substitution using the hide-set mechanism.
 *
 * The preprocessing loop is a state machine that:
 *   1. Reads tokens from the lexer
 *   2. If the token is a NAME, checks if it's a macro and expands it
 *   3. If the token is SHARP at the start of a line, handles a directive
 *   4. Otherwise, emits the token to the output
 *
 * Conditional inclusion (#if/#ifdef/#ifndef/#elif/#else/#endif) is
 * handled by tracking a nesting stack and skipping tokens when the
 * condition is false.
 *
 * Dependencies:
 *   cephyrpp_priv.h     — all internal types
 *   cephyrpp_lexer.c    — tokenizer
 *   cephyrpp_macro.c    — macro definition and substitution
 *   cephyrpp_eval.c     — #if expression evaluation
 *   cephyrpp_hash.c     — hash table for macro storage
 */

#include "cephyrpp_priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

/* ── conditional inclusion state ───────────────────────────────────── */

#define COND_STACK_MAX  32

typedef struct {
    int state;
    int parent_skip;
    int branch_taken;
    int seen_else;
} cond_state_t;

static int cephyrpp_process(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht);

/* ── forward declarations ──────────────────────────────────────────── */

static int cephyrpp_handle_directive(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht,
                                  cond_state_t *stack, int *depth,
                                  int skipping);

static void emit_newline(cephyrpp_lexer_state_t *ls)
{
    cephyrpp_token_t token = { .type = NEWLINE, .line = ls->line };
    cephyrpp_print_token(ls, &token, 0);
}

char *cephyrpp_quote_filename(const char *name)
{
    size_t size = strlen(name) * 4 + 3;
    char *quoted = malloc(size);
    if (!quoted) return NULL;
    size_t used = 0;
    quoted[used++] = '"';
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p) {
        if (*p < 32 || *p == 127) {
            used += (size_t)snprintf(quoted + used, size - used, "\\%03o", *p);
        } else {
            if (*p == '\\' || *p == '"' || *p == '?') quoted[used++] = '\\';
            quoted[used++] = (char)*p;
        }
    }
    quoted[used++] = '"';
    quoted[used] = '\0';
    return quoted;
}

static void emit_line_marker(cephyrpp_lexer_state_t *ls)
{
    if (!(ls->flags & CEPHYRPP_F_LINE_NUM)) return;
    char *quoted = cephyrpp_quote_filename(ls->source_name);
    if (!quoted) return;
    size_t size = strlen(quoted) + 32;
    char *marker = malloc(size);
    if (!marker) {
        free(quoted);
        return;
    }
    snprintf(marker, size, "# %ld %s", ls->line, quoted);
    free(quoted);
    cephyrpp_token_fifo_t *output = ls->output_fifo;
    if (output->nt && output->t[output->nt - 1].type != NEWLINE)
        emit_newline(ls);
    cephyrpp_token_t token = { .type = CONTEXT, .line = ls->line, .name = marker };
    cephyrpp_print_token(ls, &token, 0);
    free(marker);
    emit_newline(ls);
}

static int cephyrpp_include_file(cephyrpp_lexer_state_t *parent, cephyrpp_hash_t *ht,
                              const char *path, int angled)
{
    char resolved[4096];
    FILE *input = NULL;
    if (!path || !*path || parent->include_depth >= 64) return -1;
    if (path[0] == '/') {
        snprintf(resolved, sizeof(resolved), "%s", path);
        input = fopen(resolved, "r");
    } else {
        if (!angled && parent->input_name && strchr(parent->input_name, '/')) {
            char base[4096];
            snprintf(base, sizeof(base), "%s", parent->input_name);
            char *slash = strrchr(base, '/');
            *slash = '\0';
            snprintf(resolved, sizeof(resolved), "%s/%s", base, path);
            input = fopen(resolved, "r");
        }
        for (size_t i = 0; !input && i < parent->include_count; i++) {
            snprintf(resolved, sizeof(resolved), "%s/%s",
                     parent->include_paths[i], path);
            input = fopen(resolved, "r");
        }
        if (!input && !angled) {
            snprintf(resolved, sizeof(resolved), "%s", path);
            input = fopen(resolved, "r");
        }
    }
    if (!input) return -1;
    for (size_t i = 0; i < parent->once_count; i++)
        if (!strcmp(parent->once_names[i], resolved)) {
            fclose(input);
            return 0;
        }

    cephyrpp_lexer_state_t child;
    cephyrpp_lexer_init(&child, input, parent->output, parent->flags);
    child.include_paths = parent->include_paths;
    child.include_count = parent->include_count;
    child.include_depth = parent->include_depth + 1;
    child.source_name = strdup(resolved);
    child.input_name = resolved;
    child.once_names = parent->once_names;
    child.once_count = parent->once_count;
    child.once_mem = parent->once_mem;
    emit_line_marker(&child);
    int status = cephyrpp_process(&child, ht);
    if (child.output_fifo->nt && child.output_fifo->t[child.output_fifo->nt - 1].type != NEWLINE)
        emit_newline(&child);
    for (size_t i = 0; i < child.output_fifo->nt; i++)
        cephyrpp_print_token(parent, &child.output_fifo->t[i], 0);
    parent->once_names = child.once_names;
    parent->once_count = child.once_count;
    parent->once_mem = child.once_mem;
    free(child.source_name);
    child.source_name = NULL;
    child.once_names = NULL;
    child.once_count = 0;
    cephyrpp_lexer_free(&child);
    fclose(input);
    parent->line_changed = 1;
    return status;
}

/* ── main preprocessing loop ───────────────────────────────────────── */

static int cephyrpp_process(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht)
{
    cond_state_t cond_stack[COND_STACK_MAX];
    int cond_depth = 0;
    int skipping = 0;
    int at_line_start = 1;

    cond_stack[0].state = 0;
    cond_stack[0].parent_skip = 0;
    cond_stack[0].branch_taken = 0;

    for (;;) {
        int t = cephyrpp_next_token(ls);

        if (t == NONE && ls->ctok->type == NONE) {
            /* EOF */
            break;
        }

        if (t == NEWLINE) {
            at_line_start = 1;
            emit_newline(ls);
            continue;
        }

        if (t == OPT_NONE) {
            if (!skipping)
                cephyrpp_print_token(ls, ls->ctok, 0);
            continue;
        }

        if (t == COMMENT) {
            if (!skipping) {
                if (ls->flags & CEPHYRPP_F_DISCARD_COMMENTS)
                    cephyrpp_print_space(ls);
                else
                    cephyrpp_print_token(ls, ls->ctok, 0);
            }
            continue;
        }

        /* ── handle directive ───────────────────────────────────── */
        if (at_line_start && (t == SHARP || t == DIG_SHARP)) {
            long line = ls->line;
            if (cephyrpp_handle_directive(ls, ht, cond_stack, &cond_depth, skipping))
                return 1;
            skipping = cond_depth > 0 ? cond_stack[cond_depth - 1].state : 0;
            at_line_start = 1;
            if (ls->line_changed) {
                emit_line_marker(ls);
                ls->line_changed = 0;
            } else {
                while (line++ < ls->line)
                    emit_newline(ls);
            }
            continue;
        }

        at_line_start = 0;

        if (skipping) continue;

        /* ── macro expansion ────────────────────────────────────── */
        if (t == NAME) {
            cephyrpp_macro_t *m = cephyrpp_hash_get(ht, ls->ctok->name);
            if (m) {
                if (cephyrpp_substitute_macro(ls, ht, m, NULL, 0, 0, ls->line))
                    return 1;
                continue;
            }
        }

        /* ── emit token ─────────────────────────────────────────── */
        cephyrpp_print_token(ls, ls->ctok, 0);
    }

    return cond_depth != 0 || ls->lex_error;
}

static void consume_line(cephyrpp_lexer_state_t *ls)
{
    while (ls->ctok->type != NONE && ls->ctok->type != NEWLINE)
        cephyrpp_next_token(ls);
}

static int conditional_value(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht, int *value)
{
    cephyrpp_token_fifo_t expr = {0};
    cephyrpp_token_fifo_t *output = ls->output_fifo;
    ls->output_fifo = &expr;
    int token, defined = 0, status = 0;
    while ((token = cephyrpp_next_token(ls)) != NEWLINE && token != NONE) {
        if (ttMWS(token)) continue;
        if (token == NAME && !defined) {
            const char *name = ls->ctok->name;
            if (!strcmp(name, "defined"))
                defined = 1;
            else {
                cephyrpp_macro_t *macro = cephyrpp_macro_get(ht, name);
                if (macro) {
                    status |= cephyrpp_substitute_macro(ls, ht, macro, NULL, 0, 0, ls->line);
                    continue;
                }
            }
        } else if (defined && token != LPAR) {
            defined = 0;
        }
        cephyrpp_print_token(ls, ls->ctok, 0);
    }
    ls->output_fifo = output;
    int error = 0;
    *value = cephyrpp_eval_expr(&expr, ht, &error, 1) != 0;
    cephyrpp_fifo_free_contents(&expr);
    return status || error;
}

/* ── directive handler ─────────────────────────────────────────────── */

static int cephyrpp_handle_directive(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht,
                                  cond_state_t *stack, int *depth,
                                  int skipping)
{
    /* skip whitespace after # */
    int t;
    while ((t = cephyrpp_next_token(ls)) == OPT_NONE || t == COMMENT)
        ;

    if (t == NEWLINE || t == NONE) {
        /* empty directive — just a null line */
        return 0;
    }

    if (t != NAME) {
        if (ls->flags & CEPHYRPP_F_FAIL_SHARP) {
            fprintf(stderr, "%s:%ld: error: invalid preprocessing directive\n",
                    "(input)", ls->line);
        }
        /* consume rest of line */
        while ((t = cephyrpp_next_token(ls)) != NEWLINE && t != NONE)
            ;
        return skipping ? 0 : 1;
    }

    const char *directive = ls->ctok->name;

    if (!strcmp(directive, "endif")) {
        while ((t = cephyrpp_next_token(ls)) != NEWLINE && t != NONE) {}
        if (*depth == 0) return 1;
        --*depth;
        return 0;
    }
    if (!strcmp(directive, "else") || !strcmp(directive, "elif")) {
        if (*depth <= 0) return 1;
        cond_state_t *cur = &stack[*depth - 1];
        if (cur->seen_else) return 1;
        int value = 0;
        if (!strcmp(directive, "else")) {
            do { t = cephyrpp_next_token(ls); } while (t == OPT_NONE || t == COMMENT);
            if (t != NEWLINE && t != NONE) return 1;
            cur->seen_else = 1;
            value = !cur->branch_taken;
        } else if (cur->parent_skip || cur->branch_taken) {
            consume_line(ls);
        } else {
            if (conditional_value(ls, ht, &value)) return 1;
        }
        cur->state = cur->parent_skip || cur->branch_taken || !value;
        if (value && !cur->parent_skip) cur->branch_taken = 1;
        return 0;
    }
    if (!strcmp(directive, "if") || !strcmp(directive, "ifdef") ||
        !strcmp(directive, "ifndef")) {
        if (*depth >= COND_STACK_MAX) return 1;
        int parent_skip = (*depth > 0) ? stack[*depth - 1].state : 0;
        int value = 0;
        if (parent_skip) {
            consume_line(ls);
        } else if (!strcmp(directive, "if")) {
            if (conditional_value(ls, ht, &value)) return 1;
        } else {
            while ((t = cephyrpp_next_token(ls)) == OPT_NONE || t == COMMENT) {}
            if (t != NAME) return 1;
            const char *n = ls->ctok->name;
            value = !strcmp(directive, "ifdef") ?
                cephyrpp_hash_get(ht, n) != NULL : cephyrpp_hash_get(ht, n) == NULL;
            while (t != NEWLINE && t != NONE) t = cephyrpp_next_token(ls);
        }
        stack[*depth].parent_skip = parent_skip;
        stack[*depth].branch_taken = value && !parent_skip;
        stack[*depth].state = parent_skip || !value;
        stack[*depth].seen_else = 0;
        ++*depth;
        return 0;
    }

    /*
     * ── plugin dispatch ──────────────────────────────────────────
     * Try plugin handlers first.  If a plugin returns 0 (handled),
     * we skip the built-in handling entirely.
     */
    if (skipping) {
        consume_line(ls);
        return 0;
    }
    int plugin = cephyrpp_plugin_dispatch_directive(ls, ht, directive);
    if (plugin <= 0) {
        consume_line(ls);
        return plugin < 0;
    }

    /* ── built-in directives ────────────────────────────────────── */

    if (!strcmp(directive, "define")) {
        return cephyrpp_handle_define(ls, ht);
    } else if (!strcmp(directive, "undef")) {
        return cephyrpp_handle_undef(ls, ht);
    } else if (!strcmp(directive, "include")) {
        /* #include — try plugin include interception first */
        /* skip whitespace before path */
        while ((t = cephyrpp_next_token(ls)) == OPT_NONE || t == COMMENT)
            ;
        char path[4096];
        size_t used = 0;
        int angled = t == LT;
        if (angled) {
            while ((t = cephyrpp_next_token(ls)) != GT) {
                if (t == NONE || t == NEWLINE) return 1;
                const char *text = t == OPT_NONE ? " " : cephyrpp_token_name(ls->ctok);
                size_t len = strlen(text);
                if (len >= sizeof(path) - used) return 1;
                memcpy(path + used, text, len);
                used += len;
            }
        } else if (t == STRING) {
            const char *text = ls->ctok->name;
            size_t len = strlen(text);
            if (len < 2 || text[len - 1] != '"' || len - 2 >= sizeof(path)) return 1;
            used = len - 2;
            memcpy(path, text + 1, used);
        } else {
            return 1;
        }
        path[used] = '\0';
        plugin = cephyrpp_plugin_dispatch_include(ls, ht, path, angled);
        consume_line(ls);
        return plugin == 0 ? 0 : (plugin < 0 || cephyrpp_include_file(ls, ht, path, angled));
    } else if (!strcmp(directive, "error")) {
        /* #error */
        fprintf(stderr, "%s:%ld: #error ", "(input)", ls->line);
        while ((t = cephyrpp_next_token(ls)) != NEWLINE && t != NONE) {
            if (ls->ctok->name && STRING_TOKEN(ls->ctok->type))
                fprintf(stderr, "%s", ls->ctok->name);
            else if (ls->ctok->name)
                fprintf(stderr, "%s", ls->ctok->name);
        }
        fprintf(stderr, "\n");
        return 1;
    } else if (!strcmp(directive, "line")) {
        do { t = cephyrpp_next_token(ls); } while (t == OPT_NONE || t == COMMENT);
        if (t != NUMBER) return 1;
        char *end;
        long line = strtol(ls->ctok->name, &end, 10);
        if (*end || line < 1 || line > INT_MAX) return 1;
        do { t = cephyrpp_next_token(ls); } while (t == OPT_NONE || t == COMMENT);
        if (t == STRING) {
            const char *name = ls->ctok->name;
            size_t len = strlen(name);
            if (len < 2 || name[0] != '"' || name[len - 1] != '"') return 1;
            char *filename = strndup(name + 1, len - 2);
            if (!filename) return 1;
            char *out = filename;
            for (const char *p = filename; *p; ++p) {
                if (*p == '\\' && (p[1] == '\\' || p[1] == '"')) ++p;
                *out++ = *p;
            }
            *out = '\0';
            free(ls->source_name);
            ls->source_name = filename;
            do { t = cephyrpp_next_token(ls); } while (t == OPT_NONE || t == COMMENT);
        }
        if (t != NEWLINE && t != NONE) return 1;
        ls->line = line;
        ls->line_changed = 1;
    } else if (!strcmp(directive, "pragma")) {
        /*
         * #pragma — try plugin dispatch with the pragma name.
         * First token after #pragma is the pragma identifier
         * (e.g. "STDC", "once", "cephyrpp", etc.).
         */
        while ((t = cephyrpp_next_token(ls)) == OPT_NONE || t == COMMENT)
            ;
        if (t == NAME || t == STRING) {
            const char *pname = ls->ctok->name ? ls->ctok->name : "";
            plugin = cephyrpp_plugin_dispatch_pragma(ls, ht, pname);
            consume_line(ls);
            return plugin < 0;
        }
        /* fall through: consume rest of line */
        consume_line(ls);
    } else {
        /* unknown directive — already tried plugin dispatch above */
        if (ls->flags & CEPHYRPP_F_WARN_STANDARD) {
            fprintf(stderr, "%s:%ld: warning: invalid preprocessing directive #%s\n",
                    "(input)", ls->line, directive);
        }
        while ((t = cephyrpp_next_token(ls)) != NEWLINE && t != NONE)
            ;
    }

    return 0;
}

/* ── public API ────────────────────────────────────────────────────── */

static int fail(cephyrpp_result_t *result, cephyrpp_error_t error, long line)
{
    if (result) {
        result->error = error;
        result->error_line = line;
        result->error_count = 1;
    }
    return 1;
}

static int apply_definition(cephyrpp_hash_t *ht, const char *definition)
{
    char *text = strdup(definition);
    if (!text) return 1;
    char *equal = strchr(text, '=');
    if (equal) {
        *equal = ' ';
    } else {
        size_t len = strlen(text);
        char *expanded = realloc(text, len + 3);
        if (!expanded) {
            free(text);
            return 1;
        }
        text = expanded;
        memcpy(text + len, " 1", 3);
    }
    cephyrpp_lexer_state_t lexer;
    cephyrpp_lexer_init_string(&lexer, text, NULL, CEPHYRPP_F_DEFAULT_PREPROCESSOR);
    int status = cephyrpp_handle_define(&lexer, ht);
    cephyrpp_lexer_free(&lexer);
    free(text);
    return status;
}

static int run(cephyrpp_lexer_state_t *ls, const char *source_name,
               const cephyrpp_options_t *options, cephyrpp_result_t *result)
{
    cephyrpp_hash_t *ht = cephyrpp_hash_create(256, CEPHYRPP_HASH_SEED);
    if (!ht) return fail(result, CEPHYRPP_ERR_MEMORY, 0);
    cephyrpp_macro_init(ht);
    ls->source_name = strdup(source_name ? source_name : "(input)");
    ls->input_name = source_name;
    if (!ls->source_name) {
        cephyrpp_hash_destroy(ht);
        return fail(result, CEPHYRPP_ERR_MEMORY, 0);
    }
    ls->include_paths = options->include_paths;
    ls->include_count = options->include_count;
    if (!options->discard_comments) ls->flags &= ~CEPHYRPP_F_DISCARD_COMMENTS;
    if (!options->handle_trigraphs) ls->flags &= ~CEPHYRPP_F_HANDLE_TRIGRAPHS;
    if (!options->warn_standard) ls->flags &= ~CEPHYRPP_F_WARN_STANDARD;
    if (!options->emit_line_directives) ls->flags &= ~CEPHYRPP_F_LINE_NUM;

    static const char *versions[] = {
        NULL, "__STDC_VERSION__=199901L", "__STDC_VERSION__=201112L",
        "__STDC_VERSION__=201710L", "__STDC_VERSION__=202311L", "__STDC_VERSION__=201112L"
    };
    int status = 0;
    if (options->lang >= CEPHYRPP_LANG_C89 && options->lang <= CEPHYRPP_LANG_GNUC &&
        versions[options->lang])
        status = apply_definition(ht, versions[options->lang]);
    if (options->freestanding)
        status |= apply_definition(ht, "__STDC_HOSTED__=0");
    for (size_t i = 0; i < options->define_count; ++i)
        status |= apply_definition(ht, options->defines[i]);
    for (size_t i = 0; i < options->undefine_count; ++i)
        cephyrpp_hash_del(ht, options->undefines[i]);
    for (size_t i = 0; i < options->macro_count; ++i) {
        const cephyrpp_macro_option_t *macro = &options->macros[i];
        if (macro->define)
            status |= apply_definition(ht, macro->text);
        else
            cephyrpp_hash_del(ht, macro->text);
    }
    if (cephyrpp_plugin_begin() < 0) {
        cephyrpp_hash_destroy(ht);
        return fail(result, CEPHYRPP_ERR_MEMORY, 0);
    }
    if (options->plugin_dir && cephyrpp_plugin_load_dir(options->plugin_dir) < 0)
        status = 1;
    if (!status) {
        emit_line_marker(ls);
        status = cephyrpp_process(ls, ht);
    }
    cephyrpp_plugin_end();
    if (!status) {
        FILE *out = ls->output;
        size_t count = ls->output_fifo->nt;
        while (count && ls->output_fifo->t[count - 1].type == NEWLINE) --count;
        size_t trailing = ls->output_fifo->nt - count;
        for (size_t i = 0; i < count; ++i) {
            cephyrpp_token_t *token = &ls->output_fifo->t[i];
            if (token->type == NEWLINE) fputc('\n', out);
            else if (ttMWS(token->type) && token->type != COMMENT) fputc(' ', out);
            else fputs(cephyrpp_token_name(token), out);
        }
        if (count) fputc('\n', out);
    }
    cephyrpp_hash_destroy(ht);
    if (ferror(ls->output) || (ls->input && ferror(ls->input)))
        return fail(result, CEPHYRPP_ERR_IO, ls->line);
    return status ? fail(result, CEPHYRPP_ERR_SYNTAX, ls->line) : 0;
}

int cephyrpp_preprocess_string(const char *source, const char *source_name, FILE *output,
                              const cephyrpp_options_t *options, cephyrpp_result_t *result)
{
    if (result) memset(result, 0, sizeof(*result));
    if (!source || !output) return fail(result, CEPHYRPP_ERR_INTERNAL, 0);
    cephyrpp_options_t defaults = cephyrpp_options_default(CEPHYRPP_LANG_C11);
    cephyrpp_lexer_state_t ls;
    cephyrpp_lexer_init_string(&ls, source, output, CEPHYRPP_F_DEFAULT_PREPROCESSOR);
    int status = run(&ls, source_name, options ? options : &defaults, result);
    cephyrpp_lexer_free(&ls);
    return status;
}

int cephyrpp_preprocess_stream(FILE *input, const char *source_name, FILE *output,
                              const cephyrpp_options_t *options, cephyrpp_result_t *result)
{
    if (result) memset(result, 0, sizeof(*result));
    if (!input || !output) return fail(result, CEPHYRPP_ERR_INTERNAL, 0);
    cephyrpp_options_t defaults = cephyrpp_options_default(CEPHYRPP_LANG_C11);
    cephyrpp_lexer_state_t ls;
    cephyrpp_lexer_init(&ls, input, output, CEPHYRPP_F_DEFAULT_PREPROCESSOR);
    int status = run(&ls, source_name, options ? options : &defaults, result);
    cephyrpp_lexer_free(&ls);
    return status;
}

int cephyrpp_preprocess(const char *input_path, const char *output_path,
                        const cephyrpp_options_t *options, cephyrpp_result_t *result)
{
    if (result) memset(result, 0, sizeof(*result));
    FILE *input = input_path ? fopen(input_path, "r") : NULL;
    if (!input) return fail(result, CEPHYRPP_ERR_FILE_OPEN, 0);
    FILE *output = output_path ? fopen(output_path, "w") : NULL;
    if (!output) {
        fclose(input);
        return fail(result, CEPHYRPP_ERR_FILE_OPEN, 0);
    }
    int status = cephyrpp_preprocess_stream(input, input_path, output, options, result);
    fclose(input);
    if (fclose(output) && !status)
        status = fail(result, CEPHYRPP_ERR_IO, 0);
    return status;
}

void cephyrpp_result_free(cephyrpp_result_t *result)
{
    if (!result) return;
    free(result->error_message);
    result->error_message = NULL;
}

const char *cephyrpp_error_string(cephyrpp_error_t e)
{
    switch (e) {
    case CEPHYRPP_OK:            return "Success";
    case CEPHYRPP_ERR_FILE_OPEN: return "Cannot open file";
    case CEPHYRPP_ERR_SYNTAX:    return "Syntax error";
    case CEPHYRPP_ERR_MEMORY:    return "Out of memory";
    case CEPHYRPP_ERR_NEST_LIMIT: return "Macro nesting limit exceeded";
    case CEPHYRPP_ERR_INTERNAL:  return "Internal error";
    case CEPHYRPP_ERR_IO:        return "Input/output error";
    default:                  return "Unknown error";
    }
}

cephyrpp_options_t cephyrpp_options_default(cephyrpp_lang_t lang)
{
    cephyrpp_options_t opts;
    memset(&opts, 0, sizeof(opts));
    opts.lang = lang;
    opts.discard_comments = 1;
    opts.emit_line_directives = 1;
    opts.warn_standard = 1;
    opts.handle_trigraphs = 1;
    return opts;
}

