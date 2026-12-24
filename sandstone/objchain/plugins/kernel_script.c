#define _POSIX_C_SOURCE 200809L
#include "kernel_internal.h"
#include <ctype.h>
#include <errno.h>
#include <fnmatch.h>
#include <stdlib.h>
#include <string.h>

enum {
    END = 256, NAME, QUOTED, DISCARD, EQ, NE, LE, GE, SHL, SHR, AND, OR,
    ADD_ASSIGN, SUB_ASSIGN, MUL_ASSIGN, DIV_ASSIGN, AND_ASSIGN, OR_ASSIGN,
    EX_NUMBER, EX_SYMBOL, EX_DOT, EX_NEGATE, EX_TERNARY, EX_ALIGN, EX_ABSOLUTE,
    EX_ADDR, EX_LOADADDR, EX_SIZEOF, EX_ALIGNOF, EX_DEFINED, EX_MIN, EX_MAX,
    EX_ASSERT, EX_CONSTANT
};

enum { ASSIGN, OUTPUT, SELECT, DATA, FILL, ASSERTION };
enum { SORT_NAME = 1, SORT_ALIGN, SORT_PRIORITY };
enum { SECTION_NORMAL, SECTION_INFO, SECTION_NOLOAD };
enum { EVAL_ERROR = -1, EVAL_OK, EVAL_DEFER };

typedef struct {
    const char *start;
    size_t length, line;
    int kind;
} Token;

typedef struct {
    uint32_t first, last;
} Block;

typedef struct {
    int kind;
    size_t line;
    uint32_t left, right, third;
    char *name;
    uint64_t number;
} Expr;

typedef struct {
    char *name;
    int sorts[2];
} Pattern;

typedef struct {
    uint32_t next, expr, output, previous, context;
    size_t line;
    int kind, op, provide, hidden, active, status;
    char *name;
    uint64_t dot, value;
    Pattern *patterns;
    size_t pattern_count, pattern_capacity;
    uint32_t *matches;
    size_t match_count, match_capacity;
} Statement;

typedef struct {
    char *name;
    Block body;
    uint32_t address, load, alignment, subalignment, fill, result;
    uint64_t segment_mask, input_align, flags, merge_flags, vma, lma, size, align;
    uint64_t merge_entsize;
    size_t line;
    int type, discard, explicit_segments, ready, load_ready, complete;
} Output;

typedef struct {
    const char *path, *cursor, *end;
    size_t line;
    Token token;
    OcError *error;
    OcObject *object;
    OcKernelLayout *layout;
    Expr *exprs;
    size_t expr_count, expr_capacity;
    Statement *statements;
    size_t statement_count, statement_capacity;
    Output *outputs;
    size_t output_count, output_capacity;
    OcIndex output_names, input_symbols, script_symbols, segment_names;
    unsigned char *selected;
    Block root;
    uint64_t dot, segments;
    uint64_t last_vma, last_lma, max_page_size;
    uint32_t last_section;
    int have_lma;
} Script;

static int fail(const Script *script, size_t line, const char *message, const char *name)
{
    if (name)
        return oc_error(script->error, "%s:%zu: %s: %s", script->path, line, message, name);
    return oc_error(script->error, "%s:%zu: %s", script->path, line, message);
}

static int unexpected(const Script *script, const char *message)
{
    return oc_error(script->error, "%s:%zu: %s near '%.*s'", script->path,
                    script->token.line, message,
                    (int)(script->token.length < 48 ? script->token.length : 48),
                    script->token.start);
}

static int starts(const Script *script, const char *text, size_t length)
{
    return (size_t)(script->end - script->cursor) >= length &&
           !memcmp(script->cursor, text, length);
}

static int name_char(unsigned char ch)
{
    return isalnum(ch) || ch == '_' || ch == '.' || ch == '$';
}

static int advance(Script *script)
{
    for (;;) {
        while (script->cursor < script->end && isspace((unsigned char)*script->cursor))
            script->line += *script->cursor++ == '\n';
        if (starts(script, "/*", 2)) {
            size_t line = script->line;
            script->cursor += 2;
            while (script->cursor < script->end && !starts(script, "*/", 2))
                script->line += *script->cursor++ == '\n';
            if (script->cursor == script->end)
                return fail(script, line, "unterminated comment", NULL);
            script->cursor += 2;
        } else if (starts(script, "#", 1)) {
            while (script->cursor < script->end && *script->cursor != '\n')
                ++script->cursor;
        } else {
            break;
        }
    }

    Token token = {script->cursor, 0, script->line, END};
    if (script->cursor == script->end) {
        script->token = token;
        return 0;
    }
    if (starts(script, "/DISCARD/", 9)) {
        token.kind = DISCARD;
        script->cursor += 9;
    } else if (*script->cursor == '"') {
        ++script->cursor;
        while (script->cursor < script->end && *script->cursor != '"' && *script->cursor != '\n') {
            if (*script->cursor == '\\' && script->cursor + 1 < script->end &&
                script->cursor[1] != '\n')
                ++script->cursor;
            ++script->cursor;
        }
        if (script->cursor == script->end || *script->cursor++ != '"')
            return fail(script, token.line, "unterminated quoted string", NULL);
        token.kind = QUOTED;
    } else if (name_char((unsigned char)*script->cursor)) {
        while (script->cursor < script->end && name_char((unsigned char)*script->cursor))
            ++script->cursor;
        token.kind = NAME;
    } else {
        static const struct { const char *text; int kind; } operators[] = {
            {"==", EQ}, {"!=", NE}, {"<=", LE}, {">=", GE}, {"<<", SHL}, {">>", SHR},
            {"&&", AND}, {"||", OR}, {"+=", ADD_ASSIGN}, {"-=", SUB_ASSIGN},
            {"*=", MUL_ASSIGN}, {"/=", DIV_ASSIGN}, {"&=", AND_ASSIGN}, {"|=", OR_ASSIGN}
        };
        token.kind = (unsigned char)*script->cursor;
        for (size_t i = 0; i < sizeof operators / sizeof operators[0]; ++i) {
            if (starts(script, operators[i].text, 2)) {
                token.kind = operators[i].kind;
                ++script->cursor;
                break;
            }
        }
        ++script->cursor;
    }
    token.length = (size_t)(script->cursor - token.start);
    script->token = token;
    return 0;
}

static int keyword(const Script *script, const char *word)
{
    return script->token.kind == NAME && script->token.length == strlen(word) &&
           !memcmp(script->token.start, word, script->token.length);
}

static int require(Script *script, int kind, const char *message)
{
    return script->token.kind == kind ? advance(script) : unexpected(script, message);
}

static int take_name(Script *script, char **name)
{
    const Token token = script->token;
    if (token.kind != NAME && token.kind != QUOTED && token.kind != DISCARD)
        return unexpected(script, "expected a name");
    const size_t quote = token.kind == QUOTED;
    if (token.length == 2 * quote)
        return unexpected(script, "empty name");
    *name = strndup(token.start + quote, token.length - 2 * quote);
    if (!*name)
        return fail(script, token.line, "out of memory", NULL);
    return advance(script);
}

static int peek(const Script *script)
{
    Script next = *script;
    return advance(&next) ? END : next.token.kind;
}

static int add_expr(Script *script, Expr expr, uint32_t *id)
{
    Expr *exprs = oc_reserve(script->exprs, &script->expr_capacity,
                            script->expr_count + 1, sizeof *exprs, script->error);
    if (!exprs) {
        free(expr.name);
        return -1;
    }
    script->exprs = exprs;
    script->exprs[script->expr_count++] = expr;
    *id = (uint32_t)script->expr_count;
    return 0;
}

static int parse_number(const char *text, uint64_t *number)
{
    char *end;
    errno = 0;
    unsigned long long parsed = strtoull(text, &end, 0);
    if (errno || end == text)
        return -1;
    uint64_t scale = 1;
    if (*end == 'k' || *end == 'K') {
        scale = 1024;
        ++end;
    } else if (*end == 'm' || *end == 'M') {
        scale = 1024 * 1024;
        ++end;
    }
    if (*end || parsed > UINT64_MAX / scale)
        return -1;
    *number = (uint64_t)parsed * scale;
    return 0;
}

static int parse_expr(Script *, unsigned, unsigned, uint32_t *);

static int parse_function(Script *script, Expr *expr, unsigned depth)
{
    static const struct { const char *name; int kind, arguments; } funcs[] = {
        {"ABSOLUTE", EX_ABSOLUTE, 1}, {"ALIGN", EX_ALIGN, 0}, {"BLOCK", EX_ALIGN, 1},
        {"ADDR", EX_ADDR, -1}, {"LOADADDR", EX_LOADADDR, -1}, {"SIZEOF", EX_SIZEOF, -1},
        {"ALIGNOF", EX_ALIGNOF, -1}, {"DEFINED", EX_DEFINED, -1}, {"CONSTANT", EX_CONSTANT, -1},
        {"MIN", EX_MIN, 2}, {"MAX", EX_MAX, 2}, {"ASSERT", EX_ASSERT, 3}
    };
    size_t i = 0;
    while (i < sizeof funcs / sizeof funcs[0] && strcmp(expr->name, funcs[i].name))
        ++i;
    if (i == sizeof funcs / sizeof funcs[0])
        return fail(script, expr->line, "unsupported expression function", expr->name);
    expr->kind = funcs[i].kind;
    const int arguments = funcs[i].arguments;
    free(expr->name);
    expr->name = NULL;
    if (advance(script))
        return -1;
    if (arguments < 0) {
        if (take_name(script, &expr->name))
            return -1;
    } else {
        if (parse_expr(script, 0, depth + 1, &expr->left))
            return -1;
        if (arguments > 1 || (!arguments && script->token.kind == ',')) {
            if (require(script, ',', "expected ',' in function"))
                return -1;
            if (arguments == 3) {
                if (script->token.kind != QUOTED)
                    return unexpected(script, "expected a quoted ASSERT message");
                if (take_name(script, &expr->name))
                    return -1;
            } else if (parse_expr(script, 0, depth + 1, &expr->right)) {
                return -1;
            }
        }
    }
    return require(script, ')', "expected ')' after function arguments");
}

static unsigned precedence(int kind)
{
    switch (kind) {
    case OR: return 1;
    case AND: return 2;
    case '|': return 3;
    case '^': return 4;
    case '&': return 5;
    case EQ: case NE: return 6;
    case '<': case '>': case LE: case GE: return 7;
    case SHL: case SHR: return 8;
    case '+': case '-': return 9;
    case '*': case '/': case '%': return 10;
    default: return 0;
    }
}

static int parse_expr(Script *script, unsigned minimum, unsigned depth, uint32_t *id)
{
    if (depth >= 128)
        return unexpected(script, "expression nesting limit exceeded");
    Expr expr = {.kind = script->token.kind, .line = script->token.line};
    if (expr.kind == '(') {
        if (advance(script) || parse_expr(script, 0, depth + 1, id) ||
            require(script, ')', "expected ')' in expression"))
            return -1;
    } else {
        if (expr.kind == '+' || expr.kind == '-' || expr.kind == '~' || expr.kind == '!') {
            if (expr.kind == '-')
                expr.kind = EX_NEGATE;
            if (advance(script) || parse_expr(script, 11, depth + 1, &expr.left))
                return -1;
        } else if (expr.kind == NAME || expr.kind == QUOTED) {
            const int quoted = expr.kind == QUOTED;
            if (take_name(script, &expr.name)) {
                free(expr.name);
                return -1;
            }
            if (!quoted && !isdigit((unsigned char)expr.name[0]) && script->token.kind == '(') {
                if (parse_function(script, &expr, depth)) {
                    free(expr.name);
                    return -1;
                }
            } else if (!quoted && isdigit((unsigned char)expr.name[0])) {
                if (parse_number(expr.name, &expr.number)) {
                    int rc = fail(script, expr.line, "invalid integer", expr.name);
                    free(expr.name);
                    return rc;
                }
                expr.kind = EX_NUMBER;
            } else {
                expr.kind = !quoted && !strcmp(expr.name, ".") ? EX_DOT : EX_SYMBOL;
            }
        } else {
            return unexpected(script, "expected expression");
        }
        if (add_expr(script, expr, id))
            return -1;
    }
    unsigned strength;
    while ((strength = precedence(script->token.kind)) != 0 && strength >= minimum) {
        Expr binary = {.kind = script->token.kind, .line = script->token.line, .left = *id};
        if (advance(script) || parse_expr(script, strength + 1, depth + 1, &binary.right) ||
            add_expr(script, binary, id))
            return -1;
    }
    if (!minimum && script->token.kind == '?') {
        Expr conditional = {.kind = EX_TERNARY, .line = script->token.line, .left = *id};
        if (advance(script) || parse_expr(script, 0, depth + 1, &conditional.right) ||
            require(script, ':', "expected ':' in conditional expression") ||
            parse_expr(script, 0, depth + 1, &conditional.third) ||
            add_expr(script, conditional, id))
            return -1;
    }
    return 0;
}

static int expression(Script *script, uint32_t *expr)
{
    return parse_expr(script, 0, 0, expr);
}

static int add_statement(Script *script, Block *block, int kind, uint32_t *id)
{
    Statement *items = oc_reserve(script->statements, &script->statement_capacity,
                                  script->statement_count + 1, sizeof *items, script->error);
    if (!items)
        return -1;
    script->statements = items;
    *id = (uint32_t)++script->statement_count;
    items[*id - 1] = (Statement){.kind = kind, .line = script->token.line};
    if (block->last)
        items[block->last - 1].next = *id;
    else
        block->first = *id;
    block->last = *id;
    return 0;
}

static int assignment_op(int kind)
{
    return kind == '=' || (kind >= ADD_ASSIGN && kind <= OR_ASSIGN);
}

static int parse_assignment(Script *script, Block *block, int wrapper)
{
    uint32_t id;
    if (add_statement(script, block, ASSIGN, &id))
        return -1;
    Statement *stmt = &script->statements[id - 1];
    if (wrapper) {
        stmt->provide = keyword(script, "PROVIDE") || keyword(script, "PROVIDE_HIDDEN");
        stmt->hidden = !keyword(script, "PROVIDE");
        if (advance(script) || require(script, '(', "expected '(' in wrapped assignment"))
            return -1;
    }
    if (take_name(script, &stmt->name))
        return -1;
    if (!assignment_op(script->token.kind))
        return unexpected(script, "expected assignment operator");
    stmt->op = script->token.kind;
    if (!strcmp(stmt->name, ".")) {
        if (wrapper)
            return fail(script, stmt->line, "cannot wrap a location-counter assignment", NULL);
    } else {
        oc_find(&script->script_symbols, stmt->name, &stmt->previous);
        if (oc_index(&script->script_symbols, stmt->name, id, script->error))
            return -1;
    }
    if (advance(script) || expression(script, &stmt->expr))
        return -1;
    if (wrapper && require(script, ')', "expected ')' after wrapped assignment"))
        return -1;
    return require(script, ';', "expected ';' after assignment");
}

static int take_pattern(Script *script, char **name)
{
    if (script->token.kind == QUOTED)
        return take_name(script, name);
    const Token first = script->token;
    const char *end = first.start;
    while (script->token.start == end && script->token.kind != END &&
           script->token.kind != '(' && script->token.kind != ')' &&
           script->token.kind != ',' && script->token.kind != ';' &&
           script->token.kind != '{' && script->token.kind != '}' &&
           script->token.kind != QUOTED) {
        end += script->token.length;
        if (advance(script))
            return -1;
    }
    if (end == first.start)
        return unexpected(script, "expected input section pattern");
    *name = strndup(first.start, (size_t)(end - first.start));
    return *name ? 0 : fail(script, first.line, "out of memory", NULL);
}

static int sort_kind(const Script *script)
{
    if (keyword(script, "SORT") || keyword(script, "SORT_BY_NAME"))
        return SORT_NAME;
    if (keyword(script, "SORT_BY_ALIGNMENT"))
        return SORT_ALIGN;
    if (keyword(script, "SORT_BY_INIT_PRIORITY"))
        return SORT_PRIORITY;
    return 0;
}

static int parse_pattern(Script *script, Pattern *pattern)
{
    size_t levels = 0;
    int sort;
    while ((sort = sort_kind(script))) {
        if (levels == 2 || (levels == 1 && (sort == SORT_PRIORITY ||
            pattern->sorts[0] == SORT_PRIORITY || pattern->sorts[0] == sort)))
            return unexpected(script, "unsupported nested section sort");
        pattern->sorts[levels++] = sort;
        if (advance(script) || require(script, '(', "expected '(' in section sort"))
            return -1;
    }
    int no_sort = keyword(script, "SORT_NONE");
    if (no_sort && (levels || advance(script) ||
                    require(script, '(', "expected '(' after SORT_NONE")))
        return unexpected(script, "invalid SORT_NONE expression");
    if (keyword(script, "EXCLUDE_FILE"))
        return unexpected(script, "EXCLUDE_FILE requires input-file provenance");
    if (take_pattern(script, &pattern->name))
        return -1;
    for (size_t i = 0; i < levels + (size_t)no_sort; ++i)
        if (require(script, ')', "expected ')' after sorted section pattern"))
            return -1;
    return 0;
}

static int parse_selector(Script *script, Block *block)
{
    uint32_t id;
    if (add_statement(script, block, SELECT, &id))
        return -1;
    Statement *stmt = &script->statements[id - 1];
    const int keep = keyword(script, "KEEP");
    if (keep && (advance(script) || require(script, '(', "expected '(' after KEEP")))
        return -1;
    if (script->token.kind != '*' || peek(script) != '(')
        return unexpected(script, "file-qualified selectors require input-file provenance");
    if (advance(script) || advance(script))
        return -1;
    while (script->token.kind != ')') {
        Pattern *patterns = oc_reserve(stmt->patterns, &stmt->pattern_capacity,
                                       stmt->pattern_count + 1, sizeof *patterns, script->error);
        if (!patterns)
            return -1;
        stmt->patterns = patterns;
        Pattern *pattern = &patterns[stmt->pattern_count++];
        *pattern = (Pattern){0};
        if (parse_pattern(script, pattern))
            return -1;
        if (script->token.kind == ',' && advance(script))
            return -1;
    }
    if (!stmt->pattern_count)
        return unexpected(script, "expected at least one input section pattern");
    if (advance(script))
        return -1;
    return keep ? require(script, ')', "expected ')' after KEEP") : 0;
}

static int data_width(const Script *script)
{
    if (keyword(script, "BYTE")) return 1;
    if (keyword(script, "SHORT")) return 2;
    if (keyword(script, "LONG")) return 4;
    if (keyword(script, "QUAD") || keyword(script, "SQUAD")) return 8;
    return 0;
}

static int wrapped_assignment(const Script *script)
{
    return keyword(script, "PROVIDE") || keyword(script, "PROVIDE_HIDDEN") ||
           keyword(script, "HIDDEN");
}

static int parse_body(Script *script, Output *output)
{
    if (require(script, '{', "expected '{' for output section body"))
        return -1;
    Block *body = &output->body;
    while (script->token.kind != '}') {
        int width = data_width(script);
        uint32_t id;
        if (script->token.kind == ';') {
            if (advance(script)) return -1;
        } else if (keyword(script, "ASSERT")) {
            if (output->discard)
                return unexpected(script, "ASSERT inside /DISCARD/ is unsupported");
            if (add_statement(script, body, ASSERTION, &id) ||
                expression(script, &script->statements[id - 1].expr))
                return -1;
        } else if (wrapped_assignment(script) || assignment_op(peek(script))) {
            if (output->discard)
                return unexpected(script, "assignment in /DISCARD/ is unsupported");
            if (parse_assignment(script, body, wrapped_assignment(script)))
                return -1;
        } else if (width || keyword(script, "FILL")) {
            if (output->discard)
                return unexpected(script, "data directive inside /DISCARD/");
            if (add_statement(script, body, width ? DATA : FILL, &id))
                return -1;
            script->statements[id - 1].op = width;
            if (advance(script) || require(script, '(', "expected '(' after data directive") ||
                expression(script, &script->statements[id - 1].expr) ||
                require(script, ')', "expected ')' after data directive"))
                return -1;
        } else if (keyword(script, "CONSTRUCTORS") && !output->discard) {
            /* Legacy linker-set construction is not used by x86-64 ELF.
             * ELF .ctors and .init_array are ordinary input sections. */
            if (advance(script)) return -1;
        } else if (script->token.kind == '*' || keyword(script, "KEEP") ||
                   script->token.kind == NAME || script->token.kind == QUOTED) {
            if (parse_selector(script, body))
                return -1;
        } else {
            return unexpected(script, "unsupported output section directive");
        }
    }
    return advance(script);
}

static int take_optional_section_type(Script *script, Output *output)
{
    if (script->token.kind != '(')
        return 0;
    Script next = *script;
    if (advance(&next))
        return -1;
    if (keyword(&next, "INFO"))
        output->type = SECTION_INFO;
    else if (keyword(&next, "NOLOAD"))
        output->type = SECTION_NOLOAD;
    else
        return 0;
    if (advance(script) || advance(script))
        return -1;
    return require(script, ')', "expected ')' after output section type");
}

static int parse_output(Script *script)
{
    uint32_t id, other;
    if (add_statement(script, &script->root, OUTPUT, &id))
        return -1;
    Output *outputs = oc_reserve(script->outputs, &script->output_capacity,
                                 script->output_count + 1, sizeof *outputs, script->error);
    if (!outputs)
        return -1;
    script->outputs = outputs;
    script->statements[id - 1].output = (uint32_t)script->output_count;
    Output *out = &outputs[script->output_count++];
    *out = (Output){.line = script->token.line, .input_align = 1, .result = OC_ABS,
                    .merge_flags = SHF_MERGE | SHF_STRINGS,
                    .discard = script->token.kind == DISCARD};
    if (take_name(script, &out->name))
        return -1;
    if (!out->discard) {
        if (oc_find(&script->output_names, out->name, &other))
            return fail(script, out->line, "repeated output section", out->name);
        if (oc_index(&script->output_names, out->name,
                     (uint32_t)(script->output_count - 1), script->error))
            return -1;
        if (take_optional_section_type(script, out))
            return -1;
        if (script->token.kind != ':' &&
            (expression(script, &out->address) || take_optional_section_type(script, out)))
            return -1;
    }
    if (require(script, ':', "expected ':' after output section name"))
        return -1;
    while (!out->discard && (keyword(script, "AT") || keyword(script, "ALIGN") ||
                             keyword(script, "SUBALIGN"))) {
        uint32_t *field = keyword(script, "AT") ? &out->load :
                          keyword(script, "ALIGN") ? &out->alignment : &out->subalignment;
        if (*field)
            return unexpected(script, "repeated output section attribute");
        if (advance(script) || require(script, '(', "expected '(' after output section attribute") ||
            expression(script, field) ||
            require(script, ')', "expected ')' after output section attribute"))
            return -1;
    }
    if (parse_body(script, out))
        return -1;
    while (!out->discard && script->token.kind == ':') {
        char *name = NULL;
        if (advance(script) || take_name(script, &name)) {
            free(name);
            return -1;
        }
        if (!strcmp(name, "NONE")) {
            if (out->explicit_segments || script->token.kind == ':') {
                free(name);
                return unexpected(script, ":NONE cannot be combined with segments");
            }
        } else {
            uint32_t segment;
            if (!oc_find(&script->segment_names, name, &segment)) {
                int rc = fail(script, out->line, "unknown program header", name);
                free(name);
                return rc;
            }
            out->segment_mask |= UINT64_C(1) << segment;
        }
        out->explicit_segments = 1;
        free(name);
    }
    if (!out->discard && script->token.kind == '=') {
        if (advance(script) || expression(script, &out->fill))
            return -1;
    }
    return 0;
}

static int parse_phdrs(Script *script)
{
    static const struct { const char *name; uint32_t type; } types[] = {
        {"PT_NULL", PT_NULL}, {"PT_LOAD", PT_LOAD}, {"PT_DYNAMIC", PT_DYNAMIC},
        {"PT_INTERP", PT_INTERP}, {"PT_NOTE", PT_NOTE}, {"PT_SHLIB", PT_SHLIB},
        {"PT_PHDR", PT_PHDR}, {"PT_TLS", PT_TLS}, {"PT_GNU_STACK", PT_GNU_STACK},
        {"PT_GNU_RELRO", PT_GNU_RELRO}, {"PT_GNU_EH_FRAME", PT_GNU_EH_FRAME}
    };
    OcKernelLayout *layout = script->layout;
    if (layout->segment_count)
        return unexpected(script, "repeated PHDRS block");
    if (advance(script) || require(script, '{', "expected '{' after PHDRS"))
        return -1;
    while (script->token.kind != '}') {
        char *type = NULL;
        uint32_t index;
        if (layout->segment_count == 64)
            return unexpected(script, "too many script program headers");
        OcKernelSegment *segments = oc_reserve(layout->segments, &layout->segment_capacity,
            layout->segment_count + 1, sizeof *segments, script->error);
        if (!segments)
            return -1;
        layout->segments = segments;
        OcKernelSegment *segment = &segments[layout->segment_count++];
        *segment = (OcKernelSegment){0};
        if (take_name(script, &segment->name))
            return -1;
        if (oc_find(&script->segment_names, segment->name, &index))
            return fail(script, script->token.line, "repeated program header", segment->name);
        if (oc_index(&script->segment_names, segment->name,
                     (uint32_t)(layout->segment_count - 1), script->error) ||
            take_name(script, &type)) {
            free(type);
            return -1;
        }
        size_t i = 0;
        while (i < sizeof types / sizeof types[0] && strcmp(type, types[i].name))
            ++i;
        if (i < sizeof types / sizeof types[0]) {
            segment->type = types[i].type;
        } else {
            uint64_t number;
            if (parse_number(type, &number) || number > UINT32_MAX) {
                int rc = fail(script, script->token.line, "unknown program header type", type);
                free(type);
                return rc;
            }
            segment->type = (uint32_t)number;
        }
        free(type);
        while (script->token.kind != ';') {
            if (keyword(script, "FILEHDR") && !segment->filehdr) {
                segment->filehdr = 1;
                if (advance(script)) return -1;
            } else if (keyword(script, "PHDRS") && !segment->phdrs) {
                segment->phdrs = 1;
                if (advance(script)) return -1;
            } else if (keyword(script, "FLAGS") && !segment->explicit_flags) {
                char *value = NULL;
                uint64_t flags;
                if (advance(script) || require(script, '(', "expected '(' after FLAGS") ||
                    take_name(script, &value)) {
                    free(value);
                    return -1;
                }
                int invalid = parse_number(value, &flags) || flags > UINT32_MAX;
                free(value);
                if (invalid)
                    return unexpected(script, "expected constant 32-bit PHDR FLAGS");
                segment->flags = (uint32_t)flags;
                segment->explicit_flags = 1;
                if (require(script, ')', "expected ')' after FLAGS")) return -1;
            } else {
                return unexpected(script, "unsupported program header attribute");
            }
        }
        if (advance(script)) return -1;
    }
    return advance(script);
}

static int parse_target(Script *script)
{
    int arch = keyword(script, "OUTPUT_ARCH");
    size_t line = script->token.line;
    if (advance(script) || require(script, '(', "expected '(' after target directive"))
        return -1;
    size_t count = 0;
    do {
        char *name = NULL;
        if (take_pattern(script, &name))
            return -1;
        const char *required = arch ? "i386:x86-64" : "elf64-x86-64";
        int same = !strcmp(name, required);
        if (!same) {
            int rc = fail(script, line, "unsupported output target", name);
            free(name);
            return rc;
        }
        free(name);
        ++count;
        if (script->token.kind != ',')
            break;
        if (advance(script))
            return -1;
    } while (!arch && count < 3);
    if (count != 1 && count != 3)
        return unexpected(script, "expected one or three OUTPUT_FORMAT arguments");
    return require(script, ')', "expected ')' after output target");
}

static int parse_script(Script *script)
{
    int in_sections = 0, have_sections = 0;
    if (advance(script))
        return -1;
    while (script->token.kind != END) {
        uint32_t id;
        if (script->token.kind == ';') {
            if (advance(script)) return -1;
        } else if (script->token.kind == '}' && in_sections) {
            in_sections = 0;
            if (advance(script)) return -1;
        } else if (keyword(script, "SECTIONS") && !have_sections) {
            if (advance(script) || require(script, '{', "expected '{' after SECTIONS"))
                return -1;
            in_sections = have_sections = 1;
        } else if (keyword(script, "ENTRY") && !in_sections) {
            if (script->layout->entry)
                return unexpected(script, "repeated ENTRY");
            if (advance(script) || require(script, '(', "expected '(' after ENTRY") ||
                take_name(script, &script->layout->entry) ||
                require(script, ')', "expected ')' after ENTRY symbol"))
                return -1;
        } else if ((keyword(script, "OUTPUT_ARCH") || keyword(script, "OUTPUT_FORMAT")) &&
                   !in_sections) {
            if (parse_target(script)) return -1;
        } else if (keyword(script, "PHDRS") && !in_sections) {
            if (parse_phdrs(script)) return -1;
        } else if (keyword(script, "ASSERT")) {
            if (add_statement(script, &script->root, ASSERTION, &id) ||
                expression(script, &script->statements[id - 1].expr))
                return -1;
        } else if (wrapped_assignment(script) || assignment_op(peek(script))) {
            if (parse_assignment(script, &script->root, wrapped_assignment(script)))
                return -1;
        } else if (in_sections && (script->token.kind == NAME || script->token.kind == QUOTED ||
                                   script->token.kind == DISCARD)) {
            if (parse_output(script)) return -1;
        } else {
            return unexpected(script, "unsupported linker script directive");
        }
    }
    if (!have_sections || in_sections)
        return unexpected(script, "expected a complete SECTIONS block");
    return 0;
}

typedef struct {
    uint32_t input;
    const OcSection *section;
    int sorts[2];
} Match;

static unsigned long init_priority(const char *name)
{
    const char *suffix = strrchr(name, '.');
    char *end;
    if (!suffix || !isdigit((unsigned char)suffix[1]))
        return 65535;
    unsigned long priority = strtoul(suffix + 1, &end, 10);
    if (*end || priority > 65535)
        return 65535;
    return !strncmp(name, ".ctors.", 7) || !strncmp(name, ".dtors.", 7) ?
           65535 - priority : priority;
}

static int compare_matches(const void *a, const void *b)
{
    const Match *left = a, *right = b;
    for (size_t i = 0; i < 2; ++i) {
        switch (left->sorts[i]) {
        case SORT_NAME: {
            int order = strcmp(left->section->name, right->section->name);
            if (order) return order;
            break;
        }
        case SORT_ALIGN:
            if (left->section->align != right->section->align)
                return left->section->align > right->section->align ? -1 : 1;
            break;
        case SORT_PRIORITY: {
            unsigned long l = init_priority(left->section->name);
            unsigned long r = init_priority(right->section->name);
            if (l != r) return l < r ? -1 : 1;
            break;
        }
        }
    }
    return (left->input > right->input) - (left->input < right->input);
}

static int match_pattern(const char *pattern, const char *name)
{
    if (!strpbrk(pattern, "*?[\\"))
        return !strcmp(pattern, name);
    return fnmatch(pattern, name, 0) == 0;
}

static int select_sections(Script *script, Output *output, Statement *stmt)
{
    Match *matched = NULL;
    size_t capacity = 0;
    int rc = -1;
    for (size_t first = 0; first < stmt->pattern_count;) {
        const Pattern *pattern = &stmt->patterns[first];
        size_t last = first + 1, count = 0;
        if (!pattern->sorts[0])
            while (last < stmt->pattern_count && !stmt->patterns[last].sorts[0])
                ++last;
        for (size_t i = 0; i < script->object->ns; ++i) {
            if (script->selected[i])
                continue;
            const OcSection *section = &script->object->sec[i];
            size_t j = first;
            while (j < last && !match_pattern(stmt->patterns[j].name, section->name))
                ++j;
            if (j == last)
                continue;
            script->selected[i] = 1;
            if (output->discard)
                continue;
            Match *items = oc_reserve(matched, &capacity, count + 1, sizeof *items, script->error);
            if (!items) goto done;
            matched = items;
            matched[count++] = (Match){(uint32_t)i, section, {pattern->sorts[0], pattern->sorts[1]}};
            if (section->align > output->input_align)
                output->input_align = section->align;
            output->flags |= section->flags;
            if (section->size) {
                output->merge_flags &= section->flags;
                if (!section->entsize ||
                    (output->merge_entsize && output->merge_entsize != section->entsize))
                    output->merge_flags = 0;
                else
                    output->merge_entsize = section->entsize;
            }
        }
        if (count) {
            if (pattern->sorts[0])
                qsort(matched, count, sizeof *matched, compare_matches);
            uint32_t *matches = oc_reserve(stmt->matches, &stmt->match_capacity,
                                           stmt->match_count + count, sizeof *matches, script->error);
            if (!matches) goto done;
            stmt->matches = matches;
            for (size_t i = 0; i < count; ++i)
                matches[stmt->match_count++] = matched[i].input;
        }
        first = last;
    }
    rc = 0;
done:
    free(matched);
    return rc;
}

static int choose_inputs(Script *script, OcKernelOrphans orphans)
{
    for (size_t i = 0; i < script->output_count; ++i) {
        Output *output = &script->outputs[i];
        for (uint32_t id = output->body.first; id; id = script->statements[id - 1].next) {
            Statement *stmt = &script->statements[id - 1];
            if (stmt->kind == SELECT && select_sections(script, output, stmt))
                return -1;
        }
    }
    for (size_t i = 0; i < script->object->ns; ++i) {
        const OcSection *input = &script->object->sec[i];
        if (script->selected[i] || orphans == OC_KERNEL_ORPHAN_DISCARD || !input->size)
            continue;
        if (orphans == OC_KERNEL_ORPHAN_ERROR)
            return fail(script, 1, "unplaced input section", input->name);
        if (orphans == OC_KERNEL_ORPHAN_WARN)
            fprintf(stderr, "%s: warning: placing orphan input section %s\n", script->path, input->name);
    }
    return 0;
}

static int align_address(const Script *script, size_t line, uint64_t address,
                         uint64_t alignment, uint64_t *result)
{
    if (!oc_alignment(alignment))
        return fail(script, line, "alignment must be a supported power of two", NULL);
    const uint64_t adjustment = (0 - address) & (alignment - 1);
    if (adjustment > UINT64_MAX - address)
        return fail(script, line, "alignment overflows the address space", NULL);
    *result = address + adjustment;
    return 0;
}

static int evaluate(Script *, uint32_t, uint64_t, unsigned, uint64_t *);

static int eval_assignment(Script *script, Statement *stmt, unsigned depth, uint64_t *result)
{
    if (stmt->status == 2) {
        *result = stmt->value;
        return EVAL_OK;
    }
    if (stmt->status == 1 || !stmt->active)
        return EVAL_DEFER;
    stmt->status = 1;
    int rc = evaluate(script, stmt->expr, stmt->dot, depth + 1, &stmt->value);
    stmt->status = rc ? 0 : 2;
    *result = stmt->value;
    return rc;
}

static int object_symbol(Script *script, const char *name, uint64_t *result)
{
    uint32_t id;
    if (!oc_find(&script->input_symbols, name, &id))
        return EVAL_DEFER;
    const OcSymbol *symbol = &script->object->sym[id];
    if (symbol->section == OC_ABS) {
        *result = symbol->value;
        return EVAL_OK;
    }
    if (symbol->section >= script->object->ns)
        return EVAL_DEFER;
    OcKernelPlacement input = script->layout->inputs[symbol->section];
    if (input.section == OC_UNDEF)
        return EVAL_DEFER;
    *result = script->layout->sections[input.section].vma + input.offset + symbol->value;
    return EVAL_OK;
}

static int has_definition(Script *script, const char *name)
{
    uint32_t id;
    if (oc_find(&script->input_symbols, name, &id) &&
        script->object->sym[id].section != OC_UNDEF)
        return 1;
    if (!oc_find(&script->script_symbols, name, &id))
        return 0;
    for (; id; id = script->statements[id - 1].previous)
        if (script->statements[id - 1].active)
            return 1;
    return 0;
}

static int binary_value(Script *script, size_t line, int kind,
                        uint64_t left, uint64_t right, uint64_t *result)
{
    switch (kind) {
    case '+': case ADD_ASSIGN: *result = left + right; break;
    case '-': case SUB_ASSIGN: *result = left - right; break;
    case '*': case MUL_ASSIGN: *result = left * right; break;
    case '/': case DIV_ASSIGN: case '%':
        if (!right)
            return fail(script, line, "division by zero", NULL);
        *result = kind == '%' ? left % right : left / right;
        break;
    case SHL: case SHR:
        if (right >= 64)
            return fail(script, line, "invalid shift count", NULL);
        *result = kind == SHL ? left << right : left >> right;
        break;
    case '|': case OR_ASSIGN: *result = left | right; break;
    case '&': case AND_ASSIGN: *result = left & right; break;
    case '^': *result = left ^ right; break;
    case EQ: *result = left == right; break;
    case NE: *result = left != right; break;
    case '<': *result = left < right; break;
    case '>': *result = left > right; break;
    case LE: *result = left <= right; break;
    case GE: *result = left >= right; break;
    case AND: *result = left && right; break;
    case OR: *result = left || right; break;
    case EX_MIN: *result = left < right ? left : right; break;
    case EX_MAX: *result = left > right ? left : right; break;
    default: return fail(script, line, "unsupported expression operator", NULL);
    }
    return EVAL_OK;
}

static int evaluate(Script *script, uint32_t id, uint64_t dot, unsigned depth, uint64_t *result)
{
    const Expr *expr = &script->exprs[id - 1];
    if (depth >= 256)
        return fail(script, expr->line, "expression dependency limit exceeded", NULL);
    uint32_t index;
    uint64_t left, right;
    switch (expr->kind) {
    case EX_NUMBER:
        *result = expr->number;
        return EVAL_OK;
    case EX_DOT:
        *result = dot;
        return EVAL_OK;
    case EX_SYMBOL:
        if (oc_find(&script->script_symbols, expr->name, &index)) {
            for (; index; index = script->statements[index - 1].previous) {
                Statement *stmt = &script->statements[index - 1];
                if (stmt->active && stmt->status != 1)
                    return eval_assignment(script, stmt, depth, result);
            }
        }
        return object_symbol(script, expr->name, result);
    case EX_DEFINED:
        *result = (uint64_t)has_definition(script, expr->name);
        return EVAL_OK;
    case EX_CONSTANT:
        if (!strcmp(expr->name, "MAXPAGESIZE"))
            *result = script->max_page_size;
        else if (!strcmp(expr->name, "COMMONPAGESIZE"))
            *result = script->max_page_size < 0x1000 ? script->max_page_size : 0x1000;
        else
            return fail(script, expr->line, "unsupported linker constant", expr->name);
        return EVAL_OK;
    case EX_ADDR: case EX_LOADADDR: case EX_SIZEOF: case EX_ALIGNOF: {
        if (!oc_find(&script->output_names, expr->name, &index))
            return fail(script, expr->line, "unknown output section", expr->name);
        const Output *output = &script->outputs[index];
        if (expr->kind == EX_ADDR && output->ready)
            *result = output->vma;
        else if (expr->kind == EX_LOADADDR && output->load_ready)
            *result = output->lma;
        else if (expr->kind == EX_SIZEOF && output->complete)
            *result = output->size;
        else if (expr->kind == EX_ALIGNOF && output->ready)
            *result = output->align;
        else
            return EVAL_DEFER;
        return EVAL_OK;
    }
    }
    int rc = evaluate(script, expr->left, dot, depth + 1, &left);
    if (rc) return rc;
    switch (expr->kind) {
    case EX_NEGATE: *result = 0 - left; return EVAL_OK;
    case '!': *result = !left; return EVAL_OK;
    case '~': *result = ~left; return EVAL_OK;
    case EX_ABSOLUTE: *result = left; return EVAL_OK;
    case EX_ASSERT:
        if (!left)
            return fail(script, expr->line, "ASSERT failed", expr->name);
        *result = dot;
        return EVAL_OK;
    case EX_TERNARY:
        return evaluate(script, left ? expr->right : expr->third, dot, depth + 1, result);
    case EX_ALIGN:
        if (!expr->right)
            return align_address(script, expr->line, dot, left, result);
        rc = evaluate(script, expr->right, dot, depth + 1, &right);
        return rc ? rc : align_address(script, expr->line, left, right, result);
    case AND:
        if (!left) { *result = 0; return EVAL_OK; }
        break;
    case OR:
        if (left) { *result = 1; return EVAL_OK; }
        break;
    default:
        if (!expr->right) { *result = left; return EVAL_OK; }
        break;
    }
    rc = evaluate(script, expr->right, dot, depth + 1, &right);
    return rc ? rc : binary_value(script, expr->line, expr->kind, left, right, result);
}

static int need_value(Script *script, uint32_t expr, uint64_t dot, uint64_t *result)
{
    int rc = evaluate(script, expr, dot, 0, result);
    if (rc == EVAL_DEFER) {
        const Expr *root = &script->exprs[expr - 1];
        return fail(script, root->line, "unresolved expression (undefined or unavailable during layout)",
                    root->name);
    }
    return rc;
}

typedef struct {
    unsigned char bytes[8];
    size_t count;
} Pad;

static int fill_value(Script *script, uint32_t id, uint64_t dot, Pad *pad)
{
    uint64_t number;
    if (need_value(script, id, dot, &number))
        return -1;
    const Expr *expr = &script->exprs[id - 1];
    size_t width = 4;
    if (expr->kind == EX_NUMBER && expr->name[0] == '0' &&
        (expr->name[1] == 'x' || expr->name[1] == 'X')) {
        size_t digits = strspn(expr->name + 2, "0123456789abcdefABCDEF");
        if (expr->name[digits + 2] == '\0')
            width = (digits + 1) / 2;
    }
    if (!width || width > sizeof pad->bytes)
        return fail(script, expr->line, "unsupported fill width", NULL);
    pad->count = width;
    for (size_t i = 0; i < width; ++i)
        pad->bytes[width - i - 1] = (unsigned char)(number >> (8 * i));
    return 0;
}

static int append_pad(Script *script, OcSection *section, uint64_t end, const Pad *pad,
                      size_t line)
{
    if (end < section->size || end > OC_MAX)
        return fail(script, line, "location counter moves backwards or exceeds section size limit",
                    section->name);
    if (section->type == SHT_NOBITS) {
        section->size = end;
        return 0;
    }
    const size_t start = (size_t)section->size;
    if (oc_add(&section->b, NULL, (size_t)end - start, script->error))
        return -1;
    if (pad->count)
        for (size_t i = start; i < end; ++i)
            section->b.p[i] = pad->bytes[(i - start) % pad->count];
    section->size = end;
    return 0;
}

static int set_section_type(Script *script, OcSection *section, uint32_t type,
                            const Pad *pad, size_t line)
{
    if (type == SHT_NOBITS || section->type == type)
        return 0;
    if (section->type != SHT_NOBITS) {
        if (section->type != SHT_PROGBITS) {
            section->type = SHT_PROGBITS;
            section->entsize = 0;
        }
        return 0;
    }
    uint64_t end = section->size;
    section->size = 0;
    section->type = type;
    return append_pad(script, section, end, pad, line);
}

static int section_position(Script *script, OcKernelSection *output, size_t line,
                            uint64_t *position)
{
    if (output->section.size > UINT64_MAX - output->vma)
        return fail(script, line, "output address overflow", output->section.name);
    *position = output->vma + output->section.size;
    return 0;
}

static int add_input_section(Script *script, uint32_t input_id, uint32_t output_id,
                             uint64_t subalignment, const Pad *pad, int noload, size_t line)
{
    OcKernelSection *output = &script->layout->sections[output_id];
    OcSection *section = &output->section;
    const OcSection *input = &script->object->sec[input_id];
    uint64_t position = 0, aligned = 0;
    uint64_t alignment = subalignment ? subalignment : input->align;
    if (section_position(script, output, line, &position) ||
        align_address(script, line, position, alignment, &aligned))
        return -1;
    if (!noload && input->size) {
        if (section->type == SHT_NOBITS)
            section->entsize = input->entsize;
        else if (section->entsize != input->entsize)
            section->entsize = 0;
        if (set_section_type(script, section, input->type, pad, line))
            return -1;
    }
    if (append_pad(script, section, aligned - output->vma, pad, line))
        return -1;
    if (input->size > OC_MAX - section->size)
        return fail(script, line, "output section size limit exceeded", section->name);
    script->layout->inputs[input_id] = (OcKernelPlacement){output_id, section->size};
    if (!noload && section->type != SHT_NOBITS &&
        oc_add(&section->b, input->b.p, (size_t)input->size, script->error))
        return -1;
    section->size += input->size;
    return 0;
}

static int add_output_section(Script *script, const char *name, uint64_t align,
                              uint64_t flags, uint64_t vma, uint64_t lma,
                              uint64_t segments, uint32_t *id)
{
    OcKernelLayout *layout = script->layout;
    OcKernelSection *sections = oc_reserve(layout->sections, &layout->section_capacity,
                                           layout->section_count + 1, sizeof *sections, script->error);
    if (!sections)
        return -1;
    layout->sections = sections;
    *id = (uint32_t)layout->section_count++;
    OcKernelSection *out = &sections[*id];
    *out = (OcKernelSection){.vma = vma, .lma = lma, .segments = segments};
    out->section.type = SHT_NOBITS;
    out->section.align = align;
    out->section.flags = flags & ~(uint64_t)(SHF_GROUP | SHF_INFO_LINK | SHF_LINK_ORDER);
    return (out->section.name = oc_string(name, script->error)) ? 0 : -1;
}

static int apply_assignment(Script *script, Statement *stmt, uint64_t dot, uint64_t *result)
{
    stmt->dot = dot;
    if (stmt->provide) {
        uint32_t old;
        if (!oc_find(&script->input_symbols, stmt->name, &old) ||
            script->object->sym[old].section != OC_UNDEF || has_definition(script, stmt->name))
            return 0;
    }
    stmt->active = 1;
    if (stmt->op == '=') {
        uint64_t ignored;
        const int rc = eval_assignment(script, stmt, 0, &ignored);
        return rc == EVAL_ERROR ? -1 : 0;
    }
    uint64_t left = dot, right;
    if (strcmp(stmt->name, ".")) {
        uint32_t previous = stmt->previous;
        while (previous && !script->statements[previous - 1].active)
            previous = script->statements[previous - 1].previous;
        int rc = previous ? eval_assignment(script, &script->statements[previous - 1], 0, &left) :
                            object_symbol(script, stmt->name, &left);
        if (rc == EVAL_DEFER)
            return fail(script, stmt->line, "compound assignment requires a defined symbol", stmt->name);
        if (rc) return -1;
    }
    stmt->status = 1;
    if (need_value(script, stmt->expr, dot, &right) ||
        binary_value(script, stmt->line, stmt->op, left, right, result))
        return -1;
    stmt->status = 2;
    stmt->value = *result;
    return 0;
}

static int constant_offset(const Script *script, uint32_t id, unsigned depth)
{
    if (!id || depth >= 128)
        return 0;
    const Expr *expr = &script->exprs[id - 1];
    if (expr->kind == EX_NUMBER)
        return 1;
    if (!(precedence(expr->kind) || expr->kind == EX_NEGATE ||
          expr->kind == '~' || expr->kind == '!' || expr->kind == EX_TERNARY))
        return 0;
    return constant_offset(script, expr->left, depth + 1) &&
           (!expr->right || constant_offset(script, expr->right, depth + 1)) &&
           (!expr->third || constant_offset(script, expr->third, depth + 1));
}

static int update_location(Script *script, Statement *stmt, uint64_t dot, uint64_t *next)
{
    if (stmt->op == '=')
        return need_value(script, stmt->expr, dot, next);
    return apply_assignment(script, stmt, dot, next);
}

static int emit_body(Script *script, const Output *out, uint32_t output_id, uint64_t subalignment,
                     int *have_input, int *sets_location)
{
    OcKernelSection *output = &script->layout->sections[output_id];
    OcSection *section = &output->section;
    Pad pad = {0};
    if (out->fill && fill_value(script, out->fill, output->vma, &pad))
        return -1;
    for (uint32_t id = out->body.first; id; id = script->statements[id - 1].next) {
        Statement *stmt = &script->statements[id - 1];
        uint64_t dot = 0, next = 0;
        if (section_position(script, output, stmt->line, &dot))
            return -1;
        switch (stmt->kind) {
        case ASSIGN:
            if (strcmp(stmt->name, ".")) {
                stmt->context = output_id;
                if (apply_assignment(script, stmt, dot, &next))
                    return -1;
                break;
            }
            *sets_location = 1;
            if (update_location(script, stmt, dot, &next))
                return -1;
            if (stmt->op == '=' && constant_offset(script, stmt->expr, 0)) {
                if (next > UINT64_MAX - output->vma)
                    return fail(script, stmt->line, "output address overflow", section->name);
                next += output->vma;
            }
            if (next < dot)
                return fail(script, stmt->line, "cannot move location counter backwards inside a section",
                            section->name);
            if (append_pad(script, section, next - output->vma, &pad, stmt->line))
                return -1;
            break;
        case SELECT:
            *have_input |= stmt->match_count != 0;
            for (size_t i = 0; i < stmt->match_count; ++i)
                if (add_input_section(script, stmt->matches[i], output_id, subalignment, &pad,
                                      out->type == SECTION_NOLOAD, stmt->line))
                    return -1;
            break;
        case FILL:
            if (fill_value(script, stmt->expr, dot, &pad))
                return -1;
            break;
        case DATA:
            if (out->type == SECTION_NOLOAD)
                return fail(script, stmt->line, "initialized data in NOLOAD section", section->name);
            if (set_section_type(script, section, SHT_PROGBITS, &pad, stmt->line))
                return -1;
            stmt->active = 1;
            stmt->output = output_id;
            stmt->dot = dot;
            stmt->value = section->size;
            if (append_pad(script, section, section->size + (unsigned)stmt->op, &pad, stmt->line))
                return -1;
            break;
        case ASSERTION:
            stmt->active = 1;
            stmt->dot = dot;
            break;
        }
    }
    return 0;
}

static int layout_output(Script *script, Output *out)
{
    if (out->discard)
        return 0;
    const uint64_t prev_dot = script->dot;
    uint64_t align = 1, subalignment = 0;
    if ((out->subalignment && need_value(script, out->subalignment, prev_dot, &subalignment)) ||
        (out->alignment && need_value(script, out->alignment, prev_dot, &align)))
        return -1;
    if (out->subalignment && !oc_alignment(subalignment))
        return fail(script, out->line, "invalid SUBALIGN value", out->name);
    if (!oc_alignment(align))
        return fail(script, out->line, "invalid section alignment", out->name);
    uint64_t input_align = subalignment ? subalignment : out->input_align;
    if (input_align > align)
        align = input_align;
    out->align = align;
    out->vma = out->type == SECTION_INFO ? 0 : prev_dot;
    if (out->address) {
        if (need_value(script, out->address, prev_dot, &out->vma))
            return -1;
    } else if (align_address(script, out->line, out->vma, align, &out->vma)) {
        return -1;
    }
    out->ready = 1;
    out->lma = out->vma;
    if (out->load) {
        if (need_value(script, out->load, out->vma, &out->lma))
            return -1;
    } else if (script->have_lma && !out->address && out->type != SECTION_INFO) {
        out->lma += script->last_lma - script->last_vma;
    }
    out->load_ready = 1;
    if (out->explicit_segments)
        script->segments = out->segment_mask;
    uint64_t flags = out->flags & (~(uint64_t)(SHF_MERGE | SHF_STRINGS) | out->merge_flags);
    if (out->type == SECTION_INFO)
        flags &= ~(uint64_t)SHF_ALLOC;
    uint32_t id;
    if (add_output_section(script, out->name, align, flags, out->vma, out->lma,
                           script->segments, &id))
        return -1;
    int have_input = 0, sets_location = 0;
    if (emit_body(script, out, id, subalignment, &have_input, &sets_location))
        return -1;
    OcKernelSection *section = &script->layout->sections[id];
    out->size = section->section.size;
    out->complete = 1;
    if (!have_input && !out->size && !sets_location) {
        for (uint32_t body = out->body.first; body; body = script->statements[body - 1].next) {
            Statement *stmt = &script->statements[body - 1];
            if (stmt->kind == ASSIGN)
                stmt->context = script->last_section;
        }
        free(section->section.name);
        --script->layout->section_count;
        return 0;
    }
    out->result = id;
    if ((!have_input || out->type == SECTION_NOLOAD) && out->type != SECTION_INFO)
        section->section.flags |= SHF_ALLOC | SHF_WRITE;
    if (!have_input && !out->size && out->type != SECTION_NOLOAD)
        section->section.type = SHT_PROGBITS;
    if (!(section->section.flags & SHF_ALLOC)) {
        section->segments = 0;
        return 0;
    }
    if (section_position(script, section, out->line, &script->dot))
        return -1;
    script->have_lma = 1;
    script->last_vma = out->vma;
    script->last_lma = out->lma;
    script->last_section = id;
    return 0;
}

static int layout_orphans(Script *script, OcKernelOrphans orphans)
{
    if (orphans == OC_KERNEL_ORPHAN_DISCARD || orphans == OC_KERNEL_ORPHAN_ERROR)
        return 0;
    const Pad pad = {0};
    for (size_t i = 0; i < script->object->ns; ++i) {
        const OcSection *input = &script->object->sec[i];
        if (script->selected[i] || !input->size)
            continue;
        const int allocated = (input->flags & SHF_ALLOC) != 0;
        uint64_t vma = allocated ? script->dot : 0;
        if (align_address(script, 1, vma, input->align, &vma))
            return -1;
        uint64_t lma = vma;
        if (allocated && script->have_lma)
            lma += script->last_lma - script->last_vma;
        uint32_t id;
        if (add_output_section(script, input->name, input->align, input->flags, vma, lma,
                               allocated ? script->segments : 0, &id) ||
            add_input_section(script, (uint32_t)i, id, 0, &pad, 0, 1))
            return -1;
        if (allocated && section_position(script, &script->layout->sections[id], 1, &script->dot))
            return -1;
    }
    return 0;
}

static int build_layout(Script *script, OcKernelOrphans orphans)
{
    for (uint32_t id = script->root.first; id; id = script->statements[id - 1].next) {
        Statement *stmt = &script->statements[id - 1];
        switch (stmt->kind) {
        case ASSIGN:
            if (!strcmp(stmt->name, ".")) {
                uint64_t next;
                if (update_location(script, stmt, script->dot, &next))
                    return -1;
                script->dot = next;
            } else {
                uint64_t ignored;
                stmt->context = script->last_section;
                if (apply_assignment(script, stmt, script->dot, &ignored))
                    return -1;
            }
            break;
        case OUTPUT:
            if (layout_output(script, &script->outputs[stmt->output]))
                return -1;
            break;
        case ASSERTION:
            stmt->active = 1;
            stmt->dot = script->dot;
            break;
        }
    }
    return layout_orphans(script, orphans);
}

static int make_symbol_index(Script *script)
{
    for (size_t i = 0; i < script->object->ny; ++i) {
        const OcSymbol *symbol = &script->object->sym[i];
        if (!*symbol->name || ELF64_ST_BIND(symbol->info) == STB_LOCAL)
            continue;
        uint32_t previous;
        if (oc_find(&script->input_symbols, symbol->name, &previous)) {
            const OcSymbol *old = &script->object->sym[previous];
            if (old->section != OC_UNDEF && (symbol->section == OC_UNDEF ||
                ELF64_ST_BIND(old->info) != STB_WEAK || ELF64_ST_BIND(symbol->info) == STB_WEAK))
                continue;
        }
        if (oc_index(&script->input_symbols, symbol->name, (uint32_t)i, script->error))
            return -1;
    }
    return 0;
}

static int finish_expressions(Script *script)
{
    for (size_t i = 0; i < script->statement_count; ++i) {
        Statement *stmt = &script->statements[i];
        if (!stmt->active)
            continue;
        uint64_t value;
        switch (stmt->kind) {
        case ASSIGN:
            if (strcmp(stmt->name, ".")) {
                int rc = eval_assignment(script, stmt, 0, &value);
                if (rc == EVAL_DEFER)
                    return fail(script, stmt->line, "unresolved script symbol assignment", stmt->name);
                if (rc) return -1;
            }
            break;
        case ASSERTION:
            if (need_value(script, stmt->expr, stmt->dot, &value))
                return -1;
            break;
        case DATA: {
            if (need_value(script, stmt->expr, stmt->dot, &value))
                return -1;
            OcSection *output = &script->layout->sections[stmt->output].section;
            for (int j = 0; j < stmt->op; ++j)
                output->b.p[stmt->value + (unsigned)j] = (unsigned char)(value >> (8 * j));
            break;
        }
        }
    }
    return 0;
}

static uint32_t location_section(const Script *script, uint32_t context, uint64_t address)
{
    if (context != OC_ABS)
        return context;
    for (size_t i = 0; i < script->layout->section_count; ++i) {
        const OcKernelSection *output = &script->layout->sections[i];
        if ((output->section.flags & SHF_ALLOC) &&
            address >= output->vma && address - output->vma <= output->section.size)
            return (uint32_t)i;
    }
    return OC_ABS;
}

static uint32_t expression_section(Script *, uint32_t, uint32_t, uint64_t, unsigned);

static uint32_t input_symbol_section(const Script *script, const char *name)
{
    uint32_t symbol;
    if (oc_find(&script->input_symbols, name, &symbol) &&
        script->object->sym[symbol].section < script->object->ns) {
        const OcKernelPlacement input = script->layout->inputs[script->object->sym[symbol].section];
        if (input.section != OC_UNDEF)
            return input.section;
    }
    return OC_ABS;
}

static uint32_t assignment_section(Script *script, const Statement *stmt, unsigned depth)
{
    if (depth >= 128)
        return OC_ABS;
    if (stmt->op == ADD_ASSIGN || stmt->op == SUB_ASSIGN) {
        for (uint32_t id = stmt->previous; id; id = script->statements[id - 1].previous) {
            Statement *previous = &script->statements[id - 1];
            if (previous->active)
                return assignment_section(script, previous, depth + 1);
        }
        return input_symbol_section(script, stmt->name);
    }
    return expression_section(script, stmt->expr, stmt->context, stmt->dot, depth + 1);
}

static uint32_t expression_section(Script *script, uint32_t id, uint32_t context,
                                   uint64_t dot, unsigned depth)
{
    if (depth >= 128)
        return OC_ABS;
    const Expr *expr = &script->exprs[id - 1];
    uint32_t item;
    switch (expr->kind) {
    case EX_DOT: case EX_ASSERT:
        return location_section(script, context, dot);
    case EX_ADDR:
        return oc_find(&script->output_names, expr->name, &item) ?
               script->outputs[item].result : OC_ABS;
    case EX_SYMBOL:
        if (oc_find(&script->script_symbols, expr->name, &item)) {
            for (; item; item = script->statements[item - 1].previous) {
                Statement *definition = &script->statements[item - 1];
                if (definition->active)
                    return assignment_section(script, definition, depth + 1);
            }
        }
        return input_symbol_section(script, expr->name);
    case EX_ALIGN:
        return expr->right ? expression_section(script, expr->left, context, dot, depth + 1) :
                             location_section(script, context, dot);
    case EX_TERNARY: {
        uint64_t condition;
        if (evaluate(script, expr->left, dot, 0, &condition))
            return OC_ABS;
        return expression_section(script, condition ? expr->right : expr->third, context, dot,
                                  depth + 1);
    }
    case '+': case '-': {
        uint32_t left = expression_section(script, expr->left, context, dot, depth + 1);
        if (!expr->right)
            return left;
        uint32_t right = expression_section(script, expr->right, context, dot, depth + 1);
        if (right == OC_ABS)
            return left;
        return expr->kind == '+' && left == OC_ABS ? right : OC_ABS;
    }
    default:
        return OC_ABS;
    }
}

static int publish_symbols(Script *script)
{
    if (!script->script_symbols.n)
        return 0;
    const size_t count = script->object->ny + script->script_symbols.n;
    size_t capacity = 0;
    script->layout->symbol_sections =
        oc_reserve(NULL, &capacity, count, sizeof *script->layout->symbol_sections, script->error);
    if (!script->layout->symbol_sections)
        return -1;
    for (size_t i = 0; i < count; ++i)
        script->layout->symbol_sections[i] = OC_ABS;
    /* Compute section identities before changing any original input symbols. */
    for (size_t i = 0; i < script->script_symbols.cap; ++i) {
        const OcEntry *entry = &script->script_symbols.p[i];
        if (!entry->name)
            continue;
        uint32_t id = entry->value;
        while (id && !script->statements[id - 1].active)
            id = script->statements[id - 1].previous;
        if (id) {
            Statement *stmt = &script->statements[id - 1];
            stmt->output = assignment_section(script, stmt, 0);
        }
    }
    for (size_t i = 0; i < script->script_symbols.cap; ++i) {
        const OcEntry *entry = &script->script_symbols.p[i];
        if (!entry->name)
            continue;
        uint32_t id = entry->value;
        while (id && !script->statements[id - 1].active)
            id = script->statements[id - 1].previous;
        if (!id)
            continue;
        const Statement *stmt = &script->statements[id - 1];
        uint32_t symbol_id;
        if (oc_find(&script->input_symbols, entry->name, &symbol_id)) {
            OcSymbol *symbol = &script->object->sym[symbol_id];
            symbol->section = OC_ABS;
            symbol->value = stmt->value;
            symbol->size = 0;
            if (stmt->hidden)
                symbol->vis = STV_HIDDEN;
        } else {
            OcSymbol symbol = {.name = stmt->name, .section = OC_ABS, .value = stmt->value,
                               .info = ELF64_ST_INFO(STB_GLOBAL, STT_NOTYPE),
                               .vis = stmt->hidden ? STV_HIDDEN : STV_DEFAULT};
            if (oc_symbol(script->object, symbol, &symbol_id, script->error))
                return -1;
        }
        script->layout->symbol_sections[symbol_id] = stmt->output;
    }
    return 0;
}

void oc_kernel_layout_free(OcKernelLayout *layout)
{
    if (!layout)
        return;
    for (size_t i = 0; i < layout->section_count; ++i) {
        free(layout->sections[i].section.name);
        free(layout->sections[i].section.b.p);
    }
    for (size_t i = 0; i < layout->segment_count; ++i)
        free(layout->segments[i].name);
    free(layout->entry);
    free(layout->sections);
    free(layout->segments);
    free(layout->inputs);
    free(layout->symbol_sections);
    *layout = (OcKernelLayout){0};
}

static void free_script(Script *script)
{
    for (size_t i = 0; i < script->expr_count; ++i)
        free(script->exprs[i].name);
    for (size_t i = 0; i < script->statement_count; ++i) {
        Statement *stmt = &script->statements[i];
        for (size_t j = 0; j < stmt->pattern_count; ++j)
            free(stmt->patterns[j].name);
        free(stmt->patterns);
        free(stmt->matches);
        free(stmt->name);
    }
    for (size_t i = 0; i < script->output_count; ++i)
        free(script->outputs[i].name);
    free(script->exprs);
    free(script->statements);
    free(script->outputs);
    free(script->output_names.p);
    free(script->input_symbols.p);
    free(script->script_symbols.p);
    free(script->segment_names.p);
    free(script->selected);
}

int oc_kernel_layout(OcKernelLayout *layout, OcObject *object, const char *path,
                      OcKernelOrphans orphans, uint64_t max_page_size, OcError *error)
{
    if (!layout || !object || !path || !*path)
        return oc_error(error, "native kernel linking requires an explicit linker script (-T)");
    if (object->machine != EM_X86_64)
        return oc_error(error, "native kernel script layout requires x86-64 ELF input");
    if (!oc_alignment(max_page_size))
        return oc_error(error, "invalid native kernel linker maximum page size");
    OcBytes bytes = {0};
    int rc = -1;
    Script script = {.path = path, .line = 1, .error = error, .object = object, .layout = layout,
                     .max_page_size = max_page_size, .last_section = OC_ABS};
    if (oc_read(path, &bytes, error))
        goto done;
    if (!bytes.n || memchr(bytes.p, 0, bytes.n)) {
        oc_error(error, "%s: empty linker script or embedded NUL", path);
        goto done;
    }
    script.cursor = (const char *)bytes.p;
    script.end = script.cursor + bytes.n;
    if (parse_script(&script))
        goto done;
    layout->inputs = calloc(object->ns ? object->ns : 1, sizeof *layout->inputs);
    script.selected = calloc(object->ns ? object->ns : 1, 1);
    if (!layout->inputs || !script.selected) {
        oc_error(error, "out of memory");
        goto done;
    }
    for (size_t i = 0; i < object->ns; ++i)
        layout->inputs[i].section = OC_UNDEF;
    if (make_symbol_index(&script) || choose_inputs(&script, orphans) ||
        build_layout(&script, orphans) || finish_expressions(&script) ||
        publish_symbols(&script))
        goto done;
    rc = 0;
done:
    free_script(&script);
    free(bytes.p);
    if (rc)
        oc_kernel_layout_free(layout);
    return rc;
}
