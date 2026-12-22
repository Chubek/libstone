#include "expr.h"
#include "../frontend/liblr_bridge.h"
#include "../il/il.h"
#include "../runtime/internal.h"

#include <ctype.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <tommath.h>

/* Parse before evaluating: both branches must be syntactically valid, but
 * substitutions and arithmetic in an unselected branch must not run. */
typedef enum {
    EX_LITERAL, EX_BRACED, EX_QUOTED, EX_VARIABLE, EX_COMMAND, EX_FUNCTION,
    EX_NEGATE, EX_POSITIVE, EX_NOT, EX_COMPLEMENT, EX_CONDITIONAL,
    EX_OR, EX_AND, EX_BIT_OR, EX_BIT_XOR, EX_BIT_AND,
    EX_EQ, EX_NE, EX_STR_EQ, EX_STR_NE, EX_IN, EX_NI,
    EX_LT, EX_LE, EX_GT, EX_GE, EX_STR_LT, EX_STR_LE, EX_STR_GT, EX_STR_GE,
    EX_LSHIFT, EX_RSHIFT, EX_ADD, EX_SUB, EX_MUL, EX_DIV, EX_MOD, EX_POWER
} ExprOp;

typedef struct {
    const char *text;
    size_t length;
} ExprSpan;

typedef struct ExprNode {
    ExprOp op;
    ExprSpan text;
    ExprSpan index;
    const char *sourceStart, *sourceEnd;
    const char *outerStart, *outerEnd;
    struct ExprNode *left, *right, *other;
    struct ExprNode *nextArg, *allocation, *parent;
} ExprNode;

typedef struct {
    Xtl_Interp *ip;
    const char *source, *cursor, *end;
    ExprNode *allocations;
    int status;
    const Xtl_ExprTokenSink *sink;
    const char *tokenCursor;
    const char **wordTerm;
} ExprParser;

typedef struct {
    ExprOp op;
    int priority;
} BinaryOperator;

static const BinaryOperator binaryOperators[] = {
#define XTL_EXPR_OPERATOR(spelling, operation, precedence) { operation, precedence },
#include "expr_operators.inc"
#undef XTL_EXPR_OPERATOR
};

enum { EXPR_DEPTH_LIMIT = 512 };

static ExprSpan span(const char *start, const char *end) {
    return (ExprSpan){start, (size_t)(end - start)};
}

static int word_char(unsigned char c) {
    return isalnum(c) || c == '_' || c >= 0x80;
}

static const char *skip_whitespace(const char *p, const char *end) {
    while (p < end) {
        const char *next = Xtl_LineContinuationEnd(p, end);
        if (next) p = next;
        else if (isspace((unsigned char)*p)) ++p;
        else break;
    }
    return p;
}

static const char *skip_comment(const char *p, const char *end) {
    while (p < end && *p != '\n') ++p;
    return p;
}

static void skip_space(ExprParser *parser) {
    while (parser->cursor < parser->end) {
        const char *p = parser->cursor;
        if (*p == '#') parser->cursor = skip_comment(p, parser->end);
        else if (isspace((unsigned char)*p)) ++parser->cursor;
        else if (parser->sink && (p = Xtl_LineContinuationEnd(p, parser->end)))
            parser->cursor = p;
        else break;
    }
}

static void parse_error(ExprParser *parser, Xtl_ExprError kind, const char *message,
                        const char *start, const char *end) {
    if (parser->status != XTL_OK) return;
    parser->status = XTL_ERROR;
    parser->sink->error(parser->sink->data, kind, message, start, end);
}

static void set_error_code(Xtl_Interp *ip, const char *code) {
    if (!ip) return;
    dt_free(ip->errorCodeMsg);
    ip->errorCodeMsg = dt_strdup(code);
}

static void syntax_error(ExprParser *parser, const char *message) {
    if (parser->status != XTL_OK) return;
    if (parser->sink) {
        parse_error(parser, XTL_EXPR_MISSING, message, parser->cursor, parser->cursor);
        return;
    }
    parser->status = Xtl_SetError(parser->ip, "%s in expression \"%.*s\"",
                                  message, (int)(parser->end - parser->source),
                                  parser->source);
}

static ExprNode *new_node(ExprParser *parser, ExprOp op, ExprSpan text) {
    ExprNode *node = dt_calloc(1, sizeof(*node));
    if (!node) {
        if (parser->sink)
            parse_error(parser, XTL_EXPR_LIMIT, "out of memory", parser->cursor, parser->cursor);
        else
            parser->status = Xtl_SetError(parser->ip, "out of memory");
        return NULL;
    }
    node->op = op;
    node->text = text;
    node->sourceStart = node->outerStart = text.text;
    node->sourceEnd = node->outerEnd = text.text + text.length;
    node->allocation = parser->allocations;
    parser->allocations = node;
    return node;
}

static ExprNode *source_span(ExprNode *node, const char *start, const char *end) {
    if (node) {
        node->sourceStart = node->outerStart = start;
        node->sourceEnd = node->outerEnd = end;
    }
    return node;
}

static int equal_nocase(ExprSpan text, const char *expected) {
    size_t i;
    for (i = 0; i < text.length && expected[i]; ++i) {
        if (tolower((unsigned char)text.text[i]) != expected[i]) return 0;
    }
    return i == text.length && !expected[i];
}

static int boolean_literal(ExprSpan text, int *out) {
    static const char *const names[] = {"true", "false", "yes", "no", "on", "off"};
    if (!text.length || equal_nocase(text, "o")) return 0;
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); ++i) {
        if (text.length <= strlen(names[i])) {
            char full[6];
            memcpy(full, names[i], text.length);
            full[text.length] = '\0';
            if (equal_nocase(text, full)) {
                *out = i % 2 == 0;
                return 1;
            }
        }
    }
    return 0;
}

static const char *scan_braces(ExprParser *parser, const char *p) {
    const char *after, *errorAt;
    const char *error = Xtl_ScanExprWord(p, parser->end, &after, &errorAt);
    if (!error) return after;
    syntax_error(parser, error);
    return NULL;
}

/* Tcl command and variable scanners understand nested scripts, quoted
 * brackets, namespace qualifiers and substitutions in array indices. */
static const char *scan_quote(ExprParser *parser, const char *p) {
    while (p < parser->end) {
        const char *error = NULL;
        if (*p == '"') return p + 1;
        if (*p == '[') error = Xtl_ScanBracket(p, parser->end, &p, NULL);
        else if (*p == '$') {
            Xtl_VarSpan variable = {0};
            error = Xtl_ScanVariable(p, parser->end, &variable);
            p = variable.end;
        } else if (*p == '\\' && p + 1 < parser->end) p += 2;
        else ++p;
        if (error) {
            syntax_error(parser, error);
            return NULL;
        }
    }
    syntax_error(parser, "missing close-quote");
    return NULL;
}

static int radix_digit(unsigned char c, int radix) {
    int digit;
    if (c >= '0' && c <= '9') digit = c - '0';
    else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
    else return 0;
    return digit < radix;
}

static const char *scan_digits(const char *p, const char *end, int radix) {
    while (p < end && radix_digit((unsigned char)*p, radix)) {
        const char *next = ++p;
        while (next < end && *next == '_') ++next;
        if (next < end && radix_digit((unsigned char)*next, radix)) p = next;
    }
    return p;
}

typedef enum { NUMBER_NONE, NUMBER_INT, NUMBER_DOUBLE } NumberKind;

static NumberKind radix_prefix(const char *p, const char *end, int *radix) {
    if (end - p < 2 || p[0] != '0') return NUMBER_NONE;
    switch (tolower((unsigned char)p[1])) {
        case 'b': *radix = 2; break;
        case 'o': *radix = 8; break;
        case 'd': *radix = 10; break;
        case 'x': *radix = 16; break;
        default: return NUMBER_NONE;
    }
    return NUMBER_INT;
}

/* Decimal leading zeroes are ordinary digits in Tcl 9. */
static const char *scan_number(const char *p, const char *end, NumberKind *kind, int prefixOnly) {
    const char *start = p;
    int radix;
    *kind = NUMBER_NONE;
    if (radix_prefix(p, end, &radix) == NUMBER_INT) {
        const char *digits = scan_digits(p + 2, end, radix);
        if (digits == p + 2) return p;
        *kind = NUMBER_INT;
        return digits;
    }
    p = scan_digits(p, end, 10);
    if (p != start) *kind = NUMBER_INT;
    if (p < end && *p == '.' && (!prefixOnly || end - p < 2 || p[1] != '_')) {
        const char *digits = scan_digits(p + 1, end, 10);
        if (prefixOnly && digits > p + 1 && digits < end && *digits == '_') --digits;
        if (p != start || digits != p + 1) {
            p = digits;
            *kind = NUMBER_DOUBLE;
        }
    }
    if (*kind != NUMBER_NONE && p < end && (*p == 'e' || *p == 'E')) {
        const char *exponent = p + 1, *digits;
        if (exponent < end && (*exponent == '-' || *exponent == '+')) ++exponent;
        digits = scan_digits(exponent, end, 10);
        if (prefixOnly && digits > exponent && digits < end && *digits == '_') --digits;
        if (digits != exponent) {
            p = digits;
            *kind = NUMBER_DOUBLE;
        }
    }
    return p;
}

static const char *scan_nan_payload(const char *p, const char *end) {
    if (p == end || *p != '(') return p;
    const char *digits = p + 1;
    const char *q = digits;
    while (q < end && radix_digit((unsigned char)*q, 16)) ++q;
    return q != digits && q < end && *q == ')' ? q + 1 : p;
}

static ExprNode *parse_expression(ExprParser *, int, int);
static void check_unexpected_colon(ExprParser *, int);
static const BinaryOperator *peek_binary(ExprParser *, const char *, size_t *);

static int bareword_char(ExprParser *parser, unsigned char c) {
    return parser->sink ? (isalnum(c) || c == '_') : word_char(c);
}

static const char *scan_special_number(const char *start, const char *end) {
    if (end - start < 3) return start;
    if (end - start >= 8 && equal_nocase(span(start, start + 8), "infinity")) return start + 8;
    const char *p = start + 3;
    if (equal_nocase(span(start, p), "inf")) return p;
    if (!equal_nocase(span(start, p), "nan")) return start;
    if (p == end || *p != '(') return p;
    int digits = 0;
    for (const char *q = p + 1; q < end; ++q) {
        if (isspace((unsigned char)*q)) continue;
        if (*q == ')' && digits) return q + 1;
        if (!radix_digit((unsigned char)*q, 16) || ++digits > 13) break;
    }
    return p;
}

static const char *scan_literal_number(ExprParser *parser, const char *start,
                                       const char **nameEnd) {
    const char *end = parser->end;
    const char *name = start;
    if (!parser->sink || (start < end && isalnum((unsigned char)*start))) {
        while (name < end && bareword_char(parser, (unsigned char)*name)) ++name;
    }
    *nameEnd = name;
    NumberKind kind;
    const char *p = scan_number(start, end, &kind, parser->sink != NULL);
    if (!parser->sink)
        return kind != NUMBER_NONE && (p == end || !word_char((unsigned char)*p)) ? p : start;
    if (kind == NUMBER_NONE) p = scan_special_number(start, end);
    if (p == start) return start;
    size_t operatorLength;
    return p >= name || peek_binary(parser, p, &operatorLength) ? p : start;
}

static const char *scan_function_open(ExprParser *parser, const char *p) {
    if (parser->sink) {
        ExprParser lookahead = {.cursor = p, .end = parser->end, .sink = parser->sink};
        skip_space(&lookahead);
        return lookahead.cursor;
    }
    parser->cursor = p;
    skip_space(parser);
    return parser->cursor;
}

static ExprSpan token_span(ExprParser *parser, const char *start, const char *end) {
    if (!parser->sink) return span(start, end);
    /* Tcl's token positions for regular lexemes consume comments in source
     * order even though comments do not contribute a node to the tree.
     * Unlike ordinary lexemes, a substituted word uses its actual span
     * and resumes the token stream at the end of that word. */
    const char *p = skip_whitespace(parser->tokenCursor, parser->end);
    const char *next = p;
    if (p == start) {
        next = end;
    } else if (p < parser->end) {
        size_t length;
        const char *wordEnd;
        if (*p == '#')
            next = skip_comment(p, parser->end);
        else if (peek_binary(parser, p, &length))
            next = p + length;
        else {
            next = scan_literal_number(parser, p, &wordEnd);
            if (next == p) next = wordEnd > p ? wordEnd : p + 1;
        }
    }
    parser->tokenCursor = next;
    return span(p, next);
}

static int bad_radix(ExprSpan name, char prefix, int radix) {
    if (name.length < 2 || name.text[0] != '0' || name.text[1] != prefix) return 0;
    const char *end = name.text + name.length;
    const char *digits = name.text + 2;
    const char *p = scan_digits(digits, end, radix);
    return p == digits || (p < end && (*p == '_' || isdigit((unsigned char)*p)));
}

static void bad_bareword(ExprParser *parser, ExprSpan name) {
    Xtl_ExprError kind = XTL_EXPR_BAREWORD;
    if (bad_radix(name, 'b', 2)) kind = XTL_EXPR_BAD_BINARY;
    if (bad_radix(name, 'o', 8)) kind = XTL_EXPR_BAD_OCTAL;
    parse_error(parser, kind, NULL, name.text, name.text + name.length);
}

static void bad_char(ExprParser *parser, const char *at) {
    /* A diagnostic identifies the entire UTF-8 character. */
    const char *end = at + 1;
    unsigned char lead = (unsigned char)*at;
    int max = lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3 : lead >= 0xc0 ? 2 : 1;
    while (end < parser->end && end - at < max && ((unsigned char)*end & 0xc0) == 0x80)
        ++end;
    parse_error(parser, XTL_EXPR_BADCHAR, NULL, at, end);
}

static void missing_operator(ExprParser *parser) {
    const char *p = parser->cursor, *nameEnd;
    if (p == parser->end) return;
    if (strchr("({\"[$!~", *p) && *p) {
        syntax_error(parser, "missing operator");
    } else if (*p == '=') {
        parse_error(parser, XTL_EXPR_PARTOP, "incomplete operator \"=\"", p, p + 1);
    } else if (scan_literal_number(parser, p, &nameEnd) != p) {
        syntax_error(parser, "missing operator");
    } else if (nameEnd != p) {
        const char *open = scan_function_open(parser, nameEnd);
        ExprSpan name = span(p, nameEnd);
        int boolean;
        if ((open < parser->end && *open == '(') || boolean_literal(name, &boolean) ||
            equal_nocase(name, "inf") || equal_nocase(name, "infinity") ||
            equal_nocase(name, "nan"))
            syntax_error(parser, "missing operator");
        else
            bad_bareword(parser, name);
    } else {
        bad_char(parser, p);
    }
}

static int take(ExprParser *parser, char token) {
    skip_space(parser);
    if (parser->cursor == parser->end || *parser->cursor != token) return 0;
    const char *p = parser->cursor++;
    token_span(parser, p, parser->cursor);
    return 1;
}

static ExprNode *parse_function(ExprParser *parser, ExprSpan name, int depth) {
    ExprNode *call = new_node(parser, EX_FUNCTION, name);
    ExprNode **arg;
    if (!call) return NULL;
    if (take(parser, ')'))
        return source_span(call, name.text, parser->sink ? parser->tokenCursor : parser->cursor);
    arg = &call->left;
    do {
        if (parser->sink) {
            skip_space(parser);
            const char *p = parser->cursor;
            if (arg == &call->left && (p == parser->end || *p == ',')) {
                parse_error(parser, p == parser->end ? XTL_EXPR_OPEN : XTL_EXPR_FIRST_ARG,
                            p == parser->end ? "unbalanced open paren" :
                            "missing function argument", p, p);
                return NULL;
            }
            if (p == parser->end || *p == ')') {
                syntax_error(parser, "missing function argument");
                return NULL;
            }
        }
        *arg = parse_expression(parser, 0, depth + 1);
        if (!*arg) return NULL;
        arg = &(*arg)->nextArg;
    } while (take(parser, ','));
    if (take(parser, ')'))
        return source_span(call, name.text, parser->sink ? parser->tokenCursor : parser->cursor);
    if (parser->sink && parser->cursor == parser->end)
        parse_error(parser, XTL_EXPR_OPEN, "unbalanced open paren", parser->end, parser->end);
    else if (parser->sink)
        check_unexpected_colon(parser, depth);
    else if (!parser->sink)
        syntax_error(parser, "missing close-parenthesis after function arguments");
    return NULL;
}

static ExprNode *parse_primary(ExprParser *parser, int depth) {
    const char *start, *p;
    ExprNode *node;
    ExprOp op;
    int boolean;
    skip_space(parser);
    start = parser->cursor;
    if (depth >= EXPR_DEPTH_LIMIT) {
        if (parser->sink)
            parse_error(parser, XTL_EXPR_LIMIT, "expression nested too deeply", start, start);
        else
            syntax_error(parser, "expression nested too deeply");
        return NULL;
    }
    if (start == parser->end) {
        syntax_error(parser, "missing operand");
        return NULL;
    }
    if (parser->sink && strchr("$[{\"", *start) && *start) {
        const char *at;
        const char *error = Xtl_ScanExprWord(start, parser->end, &p, &at);
        if (error) {
            parse_error(parser, XTL_EXPR_SUBSTITUTION, error, at, at);
            return NULL;
        }
        if (*start == '$' && p == start + 1) {
            bad_char(parser, start);
            return NULL;
        }
        op = *start == '$' ? EX_VARIABLE : *start == '[' ? EX_COMMAND :
             *start == '{' ? EX_BRACED : EX_QUOTED;
        parser->cursor = p;
        if (op == EX_QUOTED || (op == EX_VARIABLE && p[-1] == ')'))
            *parser->wordTerm = p - 1;
        node = new_node(parser, op, span(start, p));
        if (node) node->outerStart = skip_whitespace(parser->tokenCursor, parser->end);
        parser->tokenCursor = p;
        return node;
    }
    switch (*start) {
        case '(':
            ++parser->cursor;
            ExprSpan openToken = token_span(parser, start, parser->cursor);
            if (parser->sink) {
                skip_space(parser);
                const char *p = parser->cursor;
                if (p == parser->end || *p == ')') {
                    parse_error(parser, p == parser->end ? XTL_EXPR_OPEN : XTL_EXPR_EMPTY_GROUP,
                                p == parser->end ? "unbalanced open paren" : "empty subexpression", p, p);
                    return NULL;
                }
            }
            node = parse_expression(parser, 0, depth + 1);
            if (node && take(parser, ')')) {
                node->outerStart = openToken.text;
                node->outerEnd = parser->sink ? parser->tokenCursor : parser->cursor;
                return node;
            }
            if (node && parser->sink) {
                const char *p = parser->cursor;
                if (p == parser->end)
                    parse_error(parser, XTL_EXPR_OPEN, "unbalanced open paren", p, p);
                else if (*p == ',')
                    parse_error(parser, XTL_EXPR_COMMA, "unexpected \",\" outside function argument list", p, p);
                else
                    check_unexpected_colon(parser, depth);
            } else if (!parser->sink)
                syntax_error(parser, "missing close-parenthesis");
            return NULL;
        case '+': case '-': case '!': case '~':
            if (parser->sink && *start == '!' && parser->end - start > 1 && start[1] == '=') {
                syntax_error(parser, "missing operand");
                return NULL;
            }
            op = *start == '+' ? EX_POSITIVE : *start == '-' ? EX_NEGATE :
                 *start == '!' ? EX_NOT : EX_COMPLEMENT;
            parser->cursor++;
            node = new_node(parser, op, token_span(parser, start, start + 1));
            if (node) node->left = parse_primary(parser, depth + 1);
            return node && node->left ? source_span(node, node->text.text, node->left->outerEnd) : NULL;
        case '$': {
            Xtl_VarSpan variable = {0};
            const char *error = Xtl_ScanVariable(start, parser->end, &variable);
            if (error || !variable.name) {
                syntax_error(parser, error ? error : "invalid variable reference");
                return NULL;
            }
            parser->cursor = variable.end;
            node = new_node(parser, EX_VARIABLE, (ExprSpan){variable.name, variable.nameLen});
            if (node) node->index = (ExprSpan){variable.index, variable.indexLen};
            return source_span(node, start, parser->cursor);
        }
        case '{': case '"': case '[':
            op = *start == '{' ? EX_BRACED : *start == '"' ? EX_QUOTED : EX_COMMAND;
            if (op == EX_BRACED) p = scan_braces(parser, start);
            else if (op == EX_QUOTED) p = scan_quote(parser, start + 1);
            else {
                const char *error = Xtl_ScanBracket(start, parser->end, &p, NULL);
                if (error) {
                    syntax_error(parser, error);
                    return NULL;
                }
            }
            if (!p) return NULL;
            parser->cursor = p;
            return source_span(new_node(parser, op, span(start + 1, p - 1)), start, p);
        default:
            break;
    }
    const char *nameEnd;
    p = scan_literal_number(parser, start, &nameEnd);
    if (p != start) {
        parser->cursor = p;
        return new_node(parser, EX_LITERAL, token_span(parser, start, p));
    }
    if (parser->sink) {
        size_t length;
        if (peek_binary(parser, start, &length) || (*start && strchr("?:,)", *start))) {
            syntax_error(parser, "missing operand");
            return NULL;
        }
        if (*start == '=') {
            parse_error(parser, XTL_EXPR_PARTOP, "incomplete operator \"=\"", start, start + 1);
            return NULL;
        }
    }
    p = nameEnd;
    if (p == start) {
        if (parser->sink) bad_char(parser, start);
        else syntax_error(parser, "missing operand");
        return NULL;
    }
    ExprSpan name = span(start, p);
    parser->cursor = p;
    if (!parser->sink && equal_nocase(name, "nan")) {
        parser->cursor = scan_nan_payload(p, parser->end);
        return new_node(parser, EX_LITERAL, token_span(parser, start, parser->cursor));
    }
    if (equal_nocase(name, "inf") || equal_nocase(name, "infinity"))
        return new_node(parser, EX_LITERAL, token_span(parser, start, p));
    const char *open = scan_function_open(parser, p);
    int isBoolean = boolean_literal(name, &boolean);
    if (open < parser->end && *open == '(' &&
        (!parser->sink || !isBoolean || open == skip_whitespace(p, parser->end))) {
        ExprSpan functionName = token_span(parser, start, p);
        parser->cursor = open + 1;
        token_span(parser, open, parser->cursor);
        return parse_function(parser, functionName, depth);
    }
    if (isBoolean) return new_node(parser, EX_LITERAL, token_span(parser, start, p));
    if (parser->sink) {
        bad_bareword(parser, name);
        return NULL;
    }
    set_error_code(parser->ip, "TCL PARSE EXPR BAREWORD");
    parser->status = Xtl_SetError(parser->ip,
        "invalid bareword \"%.*s\"\nin expression \"%.*s\";\n"
        "should be \"$%.*s\" or \"{%.*s}\" or \"%.*s(...)\" or ...",
        (int)name.length, name.text, (int)(parser->end - parser->source), parser->source,
        (int)name.length, name.text, (int)name.length, name.text, (int)name.length, name.text);
    return NULL;
}

static const BinaryOperator *peek_binary(ExprParser *parser, const char *p, size_t *length) {
    size_t token, n;
    int status = Xtl_LrExprOperator(p, (size_t)(parser->end - p), &token, &n);
    if (status < 0) {
        if (parser->sink) parse_error(parser, XTL_EXPR_LIMIT, "out of memory", p, p);
        else parser->status = Xtl_SetError(parser->ip, "out of memory");
        return NULL;
    }
    if (!status || (isalpha((unsigned char)*p) && p + n < parser->end &&
        (parser->sink ? isalpha((unsigned char)p[n]) : word_char((unsigned char)p[n]))))
        return NULL;
    *length = n;
    return &binaryOperators[token];
}

static ExprNode *parse_expression(ExprParser *parser, int minimum, int depth) {
    ExprNode *lhs = parse_primary(parser, depth);
    while (lhs) {
        const BinaryOperator *entry;
        size_t length;
        ExprNode *node;
        skip_space(parser);
        entry = peek_binary(parser, parser->cursor, &length);
        if (!entry || entry->priority < minimum) break;
        node = new_node(parser, entry->op, token_span(parser, parser->cursor, parser->cursor + length));
        if (!node) return NULL;
        parser->cursor += length;
        node->left = lhs;
        node->right = parse_expression(parser, entry->priority + (entry->op != EX_POWER),
                                       depth + 1);
        if (!node->right || parser->status != XTL_OK) return NULL;
        lhs = source_span(node, lhs->outerStart, node->right->outerEnd);
    }
    if (lhs && minimum == 0 && parser->cursor < parser->end && *parser->cursor == '?') {
        const char *question = parser->cursor++;
        ExprNode *node = new_node(parser, EX_CONDITIONAL, token_span(parser, question, parser->cursor));
        if (!node) return NULL;
        node->left = lhs;
        node->right = parse_expression(parser, 0, depth + 1);
        if (!node->right || parser->status != XTL_OK || !take(parser, ':')) {
            syntax_error(parser, parser->sink ? "missing operator \":\"" : "missing colon for ternary operator");
            return NULL;
        }
        node->other = parse_expression(parser, 0, depth + 1);
        return node->other ? source_span(node, lhs->outerStart, node->other->outerEnd) : NULL;
    }
    if (lhs && parser->sink && parser->cursor < parser->end &&
        *parser->cursor && !strchr("?:,)", *parser->cursor) &&
        !peek_binary(parser, parser->cursor, &(size_t){0}))
        missing_operator(parser);
    else if (lhs && parser->sink && parser->cursor < parser->end && !*parser->cursor)
        bad_char(parser, parser->cursor);
    return lhs;
}

static void check_unexpected_colon(ExprParser *parser, int depth) {
    const char *at = parser->cursor;
    if (*at != ':') return;
    ++parser->cursor;
    if (parse_expression(parser, 0, depth + 1) &&
        parser->status == XTL_OK)
        parse_error(parser, XTL_EXPR_COLON, "unexpected operator \":\" without preceding \"?\"",
                    parser->cursor, parser->cursor);
}

static void free_expression(ExprParser *parser) {
    while (parser->allocations) {
        ExprNode *next = parser->allocations->allocation;
        dt_free(parser->allocations);
        parser->allocations = next;
    }
}

static int emit_expression(ExprNode *node, const Xtl_ExprTokenSink *sink) {
    /* A long chain of left-associative operators need not use the C stack.
     * The tree belongs to this parse; thread sibling and parent links for
     * the walk, leaving the separate allocation list intact. */
    while (node) {
        int rc = sink->emit(sink->data, XTL_EXPR_ENTER, node->sourceStart, node->sourceEnd);
        if (rc != XTL_OK) return rc;
        if (node->op == EX_LITERAL) {
            rc = sink->emit(sink->data, XTL_EXPR_LITERAL, node->sourceStart, node->sourceEnd);
        } else if (node->op <= EX_COMMAND) {
            rc = sink->emit(sink->data, XTL_EXPR_WORD, node->sourceStart, node->sourceEnd);
        } else {
            rc = sink->emit(sink->data, XTL_EXPR_OPERATOR, node->text.text,
                            node->text.text + node->text.length);
        }
        if (rc != XTL_OK) return rc;
        if (node->left) {
            if (node->right) {
                node->left->nextArg = node->right;
                node->right->nextArg = node->other;
            }
            node->left->parent = node;
            node = node->left;
            continue;
        }
        for (;;) {
            rc = sink->emit(sink->data, XTL_EXPR_LEAVE, NULL, NULL);
            if (rc != XTL_OK) return rc;
            if (node->nextArg) {
                node->nextArg->parent = node->parent;
                node = node->nextArg;
                break;
            }
            node = node->parent;
            if (!node) return XTL_OK;
        }
    }
    return XTL_OK;
}

int Xtl_ParseExprTokens(const char *text, size_t length, const Xtl_ExprTokenSink *sink,
                        const char **wordTerm) {
    ExprParser parser = {.source = text, .cursor = text, .end = text + length, .sink = sink,
                         .tokenCursor = text, .wordTerm = wordTerm};
    skip_space(&parser);
    ExprNode *node = NULL;
    if (parser.cursor == parser.end)
        parse_error(&parser, XTL_EXPR_EMPTY, "empty expression", parser.end, parser.end);
    else if (*parser.cursor == ')')
        parse_error(&parser, XTL_EXPR_CLOSE, "unbalanced close paren", parser.cursor, parser.cursor);
    else
        node = parse_expression(&parser, 0, 0);
    if (node && parser.status == XTL_OK && parser.cursor < parser.end) {
        const char *p = parser.cursor;
        if (*p == ')')
            parse_error(&parser, XTL_EXPR_CLOSE, "unbalanced close paren", p, p);
        else if (*p == ',')
            parse_error(&parser, XTL_EXPR_COMMA, "unexpected \",\" outside function argument list", p, p);
        else
            check_unexpected_colon(&parser, 0);
    }
    int rc = node && parser.status == XTL_OK ? emit_expression(node, sink) : XTL_ERROR;
    free_expression(&parser);
    return rc;
}

static Xtl_ILOp arithmetic_opcode(ExprOp op) {
    switch (op) {
    case EX_ADD: return XTL_IL_ADD;
    case EX_SUB: return XTL_IL_SUB;
    case EX_MUL: return XTL_IL_MUL;
    case EX_DIV: return XTL_IL_DIV;
    case EX_MOD: return XTL_IL_MOD;
    case EX_BIT_AND: return XTL_IL_AND;
    case EX_BIT_OR: return XTL_IL_OR;
    case EX_BIT_XOR: return XTL_IL_XOR;
    default: return XTL_IL_DONE;
    }
}

static int lowerable_binary(ExprOp op) {
    return arithmetic_opcode(op) != XTL_IL_DONE;
}

/* A root literal must already have Tcl's canonical decimal spelling.  A
 * variable or a noncanonical numeric token needs the normal expr conversion. */
static int canonical_unsigned_literal(const ExprNode *node) {
    if (!node || node->op != EX_LITERAL || !node->text.length) return 0;
    const char *p = node->text.text;
    if (p[0] == '0' && node->text.length != 1) return 0;
    for (size_t i = 0; i < node->text.length; ++i)
        if (p[i] < '0' || p[i] > '9') return 0;
    return 1;
}

static int lowerable_unary(const ExprNode *node) {
    return (node->op == EX_NEGATE || node->op == EX_POSITIVE) &&
           canonical_unsigned_literal(node->left);
}

static int lower_arithmetic_node(Xtl_ILUnit *unit, const ExprNode *node, int line, int depth) {
    if (depth >= EXPR_DEPTH_LIMIT) return -1;
    if (lowerable_unary(node)) {
        int value = lower_arithmetic_node(unit, node->left, line, depth + 1);
        if (value < 0) return -1;
        if (node->op == EX_POSITIVE) return value;
        int zero = Xtl_ILAllocTemp(unit), dst = Xtl_ILAllocTemp(unit);
        if (zero < 0 || dst < 0 || !Xtl_ILEmitConst(unit, zero, "0", line)) return -1;
        return Xtl_ILEmitArith(unit, XTL_IL_SUB, dst, zero, value, line) ? dst : -1;
    }
    if (lowerable_binary(node->op)) {
        int lhs = lower_arithmetic_node(unit, node->left, line, depth + 1);
        if (lhs < 0) return -1;
        int rhs = lower_arithmetic_node(unit, node->right, line, depth + 1);
        if (rhs < 0) return -1;
        int dst = Xtl_ILAllocTemp(unit);
        Xtl_ILOp op = arithmetic_opcode(node->op);
        return dst >= 0 && Xtl_ILEmitArith(unit, op, dst, lhs, rhs, line) ? dst : -1;
    }
    if (node->op != EX_LITERAL && (node->op != EX_VARIABLE || node->index.text)) return -1;
    /* IL textual operands are C strings. Keep length-bearing Tcl operands
     * on the general CALL path when they contain embedded NUL. */
    if (memchr(node->text.text, '\0', node->text.length)) return -1;
    int temp = Xtl_ILAllocTemp(unit);
    if (temp < 0) return -1;
    char *text = dt_strndup(node->text.text, node->text.length);
    if (!text) return -1;
    int emitted = node->op == EX_LITERAL ? Xtl_ILEmitConst(unit, temp, text, line) :
                  Xtl_ILEmitVar(unit, XTL_IL_LOADVAR, temp, text, line);
    dt_free(text);
    return emitted ? temp : -1;
}

int Xtl_LowerArithmetic(Xtl_ILUnit *unit, const char *text, size_t length, int line) {
    /* A null interpreter makes speculative syntax errors side-effect-free.
     * Emitting CALL on a failed speculation lets normal expr report them. */
    ExprParser parser = {.source = text, .cursor = text, .end = text + length};
    ExprNode *node = parse_expression(&parser, 0, 0);
    int result = -1;
    skip_space(&parser);
    if (node && (lowerable_binary(node->op) || lowerable_unary(node) ||
                 canonical_unsigned_literal(node)) && parser.status == XTL_OK &&
        parser.cursor == parser.end)
        result = lower_arithmetic_node(unit, node, line, 0);
    free_expression(&parser);
    return result;
}

typedef struct {
    NumberKind kind;
    mp_int integer;
    double real;
} Number;

static void clear_number(Number *number) {
    if (number->kind == NUMBER_INT) mp_clear(&number->integer);
    number->kind = NUMBER_NONE;
}

static int math_error(Xtl_Interp *ip, mp_err status) {
    if (status == MP_OKAY) return XTL_OK;
    return Xtl_SetError(ip, "%s", status == MP_MEM ? "out of memory"
                                                  : "integer computation exceeds limit");
}

static int read_number(Xtl_Interp *ip, Xtl_Obj *value, Number *out) {
    const char *p = value->bytes, *end = p + value->length, *digits;
    int negative = 0, radix = 10;
    NumberKind kind;
    char small[128], *buffer, *write;
    mp_err status;

    if (value->hasDouble) {
        out->kind = NUMBER_DOUBLE;
        out->real = value->doubleVal;
        return XTL_OK;
    }
    while (p < end && isspace((unsigned char)*p)) ++p;
    while (end > p && isspace((unsigned char)end[-1])) --end;
    if (p < end && (*p == '-' || *p == '+')) negative = *p++ == '-';
    if (equal_nocase(span(p, end), "inf") || equal_nocase(span(p, end), "infinity")) {
        out->real = negative ? -INFINITY : INFINITY;
        out->kind = NUMBER_DOUBLE;
        return XTL_OK;
    }
    if (end - p >= 3 && equal_nocase(span(p, p + 3), "nan") &&
        scan_nan_payload(p + 3, end) == end) {
        out->real = copysign(NAN, negative ? -1.0 : 1.0);
        out->kind = NUMBER_DOUBLE;
        return XTL_OK;
    }
    if (scan_number(p, end, &kind, 0) != end || kind == NUMBER_NONE) return XTL_OK;
    digits = radix_prefix(p, end, &radix) == NUMBER_INT ? p + 2 : p;
    size_t size = (size_t)(end - digits) + 2;
    buffer = size <= sizeof(small) ? small : dt_malloc(size);
    if (!buffer) return Xtl_SetError(ip, "out of memory");
    write = buffer;
    if (negative) *write++ = '-';
    while (digits < end) {
        if (*digits != '_') *write++ = *digits;
        ++digits;
    }
    *write = '\0';
    status = MP_OKAY;
    if (kind == NUMBER_INT) {
        status = mp_init(&out->integer);
        if (status == MP_OKAY) {
            out->kind = NUMBER_INT;
            status = mp_read_radix(&out->integer, buffer, radix);
        }
    } else {
        out->real = strtod(buffer, &write);
        if (!*write) out->kind = NUMBER_DOUBLE;
    }
    if (buffer != small) dt_free(buffer);
    return math_error(ip, status);
}

static double number_double(const Number *number) {
    return number->kind == NUMBER_INT ? mp_get_double(&number->integer)
                                      : number->real;
}

static int integer_fits_long(const mp_int *value) {
    int bits = mp_count_bits(value);
    int width = (int)(sizeof(long) * CHAR_BIT);
    return bits < width ||
           (bits == width && mp_isneg(value) == MP_YES &&
            mp_get_mag_ul(value) == (unsigned long)LONG_MAX + 1);
}

static Xtl_Obj *integer_object(Xtl_Interp *ip, const mp_int *value) {
    Xtl_Obj *obj = NULL;
    if (integer_fits_long(value)) {
        obj = Xtl_NewIntObj(mp_get_l(value));
    } else {
        int size;
        mp_err status = mp_radix_size(value, 10, &size);
        if (math_error(ip, status) != XTL_OK) return NULL;
        char *text = dt_malloc((size_t)size);
        if (text) {
            status = mp_to_decimal(value, text, (size_t)size);
            if (status == MP_OKAY) obj = Xtl_NewStringObj(text, -1);
            dt_free(text);
            if (math_error(ip, status) != XTL_OK) return NULL;
        }
    }
    if (!obj) Xtl_SetError(ip, "out of memory");
    return obj;
}

static Xtl_Obj *real_object(Xtl_Interp *ip, double value) {
    Xtl_Obj *obj;
    if (isnan(value)) {
        set_error_code(ip, "ARITH DOMAIN {domain error: argument not in valid range}");
        Xtl_SetError(ip, "domain error: argument not in valid range");
        return NULL;
    }
    if (isinf(value)) {
        obj = Xtl_NewDoubleObj(value);
    } else {
        /* Print the shortest precision that round-trips. Keep the result
         * recognizably floating point even when it is a whole number. */
        char text[64], significant[32];
        int precision, exponent;
        for (precision = 1; precision < DBL_DECIMAL_DIG; ++precision) {
            snprintf(text, sizeof(text), "%.*g", precision, value);
            if (strtod(text, NULL) == value) break;
        }
        snprintf(significant, sizeof(significant), "%.*e", precision - 1, value);
        const char *separator = strchr(significant, 'e');
        exponent = atoi(separator + 1);
        if (exponent >= -4 && exponent < 17) {
            int decimals = precision - 1 - exponent;
            snprintf(text, sizeof(text), "%.*f", decimals > 0 ? decimals : 1, value);
        } else {
            snprintf(text, sizeof(text), "%.*se%+d", (int)(separator - significant),
                     significant, exponent);
        }
        obj = Xtl_NewStringObj(text, -1);
        if (obj) {
            obj->hasDouble = 1;
            obj->doubleVal = value;
        }
    }
    if (!obj) Xtl_SetError(ip, "out of memory");
    return obj;
}

static int expression_boolean(Xtl_Interp *ip, Xtl_Obj *value, int *out) {
    Number number = {0};
    int status = read_number(ip, value, &number);
    if (status == XTL_OK) {
        switch (number.kind) {
            case NUMBER_INT:
                *out = mp_iszero(&number.integer) != MP_YES;
                break;
            case NUMBER_DOUBLE:
                if (isnan(number.real)) {
                    set_error_code(ip, "TCL VALUE DOUBLE NAN");
                    status = Xtl_SetError(ip, "floating point value is Not a Number");
                } else *out = number.real != 0.0;
                break;
            case NUMBER_NONE:
                if (!boolean_literal(span(value->bytes, value->bytes + value->length), out)) {
                    set_error_code(ip, "TCL VALUE NUMBER");
                    status = Xtl_SetError(ip, "expected boolean value but got \"%s\"",
                                          value->bytes);
                }
                break;
        }
    }
    clear_number(&number);
    return status;
}

static int compare_strings(const Xtl_Obj *a, const Xtl_Obj *b) {
    int size = a->length < b->length ? a->length : b->length;
    int difference = memcmp(a->bytes, b->bytes, (size_t)size);
    if (difference) return difference;
    return (a->length > b->length) - (a->length < b->length);
}

static int compare_numbers(Xtl_Interp *ip, const Number *a, const Number *b,
                           int *comparison, int *unordered) {
    *unordered = 0;
    if (a->kind == NUMBER_INT && b->kind == NUMBER_INT) {
        *comparison = mp_cmp(&a->integer, &b->integer);
    } else if (a->kind == NUMBER_DOUBLE && b->kind == NUMBER_DOUBLE) {
        *unordered = isnan(a->real) || isnan(b->real);
        *comparison = (a->real > b->real) - (a->real < b->real);
    } else {
        const Number *integer = a->kind == NUMBER_INT ? a : b;
        double real = a->kind == NUMBER_DOUBLE ? a->real : b->real;
        int order = 0;
        if (isnan(real)) {
            *unordered = 1;
        } else if (isinf(real)) {
            order = real > 0 ? -1 : 1;
        } else {
            mp_int truncated;
            mp_err status = mp_init(&truncated);
            if (math_error(ip, status) != XTL_OK) return XTL_ERROR;
            status = mp_set_double(&truncated, real);
            if (status == MP_OKAY) order = mp_cmp(&integer->integer, &truncated);
            mp_clear(&truncated);
            if (math_error(ip, status) != XTL_OK) return XTL_ERROR;
            if (order == 0) {
                double integral = trunc(real);
                order = (integral > real) - (integral < real);
            }
        }
        *comparison = a->kind == NUMBER_INT ? order : -order;
    }
    return XTL_OK;
}

static Xtl_Obj *compare_values(Xtl_Interp *ip, ExprOp op, Xtl_Obj *a, Xtl_Obj *b) {
    Number left = {0}, right = {0};
    int order = 0, unordered = 0, status = XTL_OK, result;
    if (op == EX_EQ || op == EX_NE || (op >= EX_LT && op <= EX_GE)) {
        status = read_number(ip, a, &left);
        if (status == XTL_OK) status = read_number(ip, b, &right);
    }
    if (status == XTL_OK && left.kind && right.kind)
        status = compare_numbers(ip, &left, &right, &order, &unordered);
    else if (status == XTL_OK)
        order = compare_strings(a, b);
    clear_number(&left);
    clear_number(&right);
    if (status != XTL_OK) return NULL;
    switch (op) {
        case EX_EQ: case EX_STR_EQ: result = !unordered && order == 0; break;
        case EX_NE: case EX_STR_NE: result = unordered || order != 0; break;
        case EX_LT: case EX_STR_LT: result = !unordered && order < 0; break;
        case EX_LE: case EX_STR_LE: result = !unordered && order <= 0; break;
        case EX_GT: case EX_STR_GT: result = !unordered && order > 0; break;
        default: result = !unordered && order >= 0; break;
    }
    return Xtl_NewIntObj(result);
}

static Xtl_Obj *contains_value(Xtl_Interp *ip, ExprOp op, Xtl_Obj *value, Xtl_Obj *list) {
    Xtl_Obj **elements;
    int count, found = 0;
    if (Xtl_SplitList(ip, list->bytes, list->length, &elements, &count) != XTL_OK) {
        Xtl_SetResultStr(ip, ip->errorMsg);
        return NULL;
    }
    for (int i = 0; i < count; ++i) {
        if (compare_strings(value, elements[i]) == 0) found = 1;
        Xtl_DecrRefCount(elements[i]);
    }
    dt_free(elements);
    return Xtl_NewIntObj(op == EX_IN ? found : !found);
}

static int integer_power(Xtl_Interp *ip, const mp_int *base, const mp_int *exponent,
                         mp_int *result) {
    if (mp_iszero(exponent) == MP_YES) {
        mp_set_l(result, 1);
    } else if (mp_count_bits(base) == 1) {
        mp_set_l(result, mp_isneg(base) == MP_YES && mp_isodd(exponent) == MP_YES ? -1 : 1);
    } else if (mp_isneg(exponent) == MP_YES) {
        if (mp_iszero(base) == MP_YES) {
            set_error_code(ip, "ARITH DOMAIN {exponentiation of zero by negative power}");
            return Xtl_SetError(ip, "exponentiation of zero by negative power");
        }
        mp_zero(result);
    } else if (mp_iszero(base) == MP_YES) {
        mp_zero(result);
    } else {
        if (mp_count_bits(exponent) > 28)
            return Xtl_SetError(ip, "exponent too large");
        return math_error(ip, mp_expt_n(base, (int)mp_get_l(exponent), result));
    }
    return XTL_OK;
}

static int integer_binary(Xtl_Interp *ip, ExprOp op, const mp_int *a, const mp_int *b,
                          mp_int *result) {
    mp_err status;
    if ((op == EX_DIV || op == EX_MOD) && mp_iszero(b) == MP_YES) {
        set_error_code(ip, "ARITH DIVZERO {divide by zero}");
        return Xtl_SetError(ip, "divide by zero");
    }
    switch (op) {
        case EX_ADD: status = mp_add(a, b, result); break;
        case EX_SUB: status = mp_sub(a, b, result); break;
        case EX_MUL: status = mp_mul(a, b, result); break;
        case EX_BIT_AND: status = mp_and(a, b, result); break;
        case EX_BIT_OR: status = mp_or(a, b, result); break;
        case EX_BIT_XOR: status = mp_xor(a, b, result); break;
        case EX_POWER: return integer_power(ip, a, b, result);
        case EX_MOD:
            status = mp_mod(a, b, result);
            break;
        case EX_DIV: {
            mp_int remainder;
            status = mp_init(&remainder);
            if (math_error(ip, status) != XTL_OK) return XTL_ERROR;
            status = mp_div(a, b, result, &remainder);
            if (status == MP_OKAY && mp_iszero(&remainder) != MP_YES &&
                mp_isneg(a) != mp_isneg(b))
                status = mp_sub_d(result, 1, result);
            mp_clear(&remainder);
            break;
        }
        case EX_LSHIFT: case EX_RSHIFT:
            if (mp_isneg(b) == MP_YES) return Xtl_SetError(ip, "negative shift argument");
            if (op == EX_RSHIFT &&
                (mp_count_bits(b) >= (int)(sizeof(int) * CHAR_BIT) ||
                 mp_get_l(b) >= mp_count_bits(a))) {
                mp_set_l(result, mp_isneg(a) == MP_YES ? -1 : 0);
                return XTL_OK;
            }
            if (mp_count_bits(b) >= (int)(sizeof(int) * CHAR_BIT) ||
                (op == EX_LSHIFT && mp_get_l(b) > INT_MAX - mp_count_bits(a)))
                return Xtl_SetError(ip, "shift argument too large");
            status = op == EX_LSHIFT ? mp_mul_2d(a, (int)mp_get_l(b), result)
                                     : mp_signed_rsh(a, (int)mp_get_l(b), result);
            break;
        default:
            return Xtl_SetError(ip, "invalid integer operator");
    }
    return math_error(ip, status);
}

static double real_binary(ExprOp op, double a, double b) {
    switch (op) {
        case EX_ADD: return a + b;
        case EX_SUB: return a - b;
        case EX_MUL: return a * b;
        case EX_DIV: return a / b;
        case EX_POWER: return pow(a, b);
        default: return NAN;
    }
}

static const char *arithmetic_type_error(const Number *number, int integerOnly) {
    if (number->kind == NUMBER_NONE) return "non-numeric string";
    if (number->kind == NUMBER_DOUBLE) {
        if (isnan(number->real)) return "non-numeric floating-point value";
        if (integerOnly) return "floating-point value";
    }
    return NULL;
}

static Xtl_Obj *arithmetic(Xtl_Interp *ip, const ExprNode *node, Xtl_Obj *a, Xtl_Obj *b) {
    Number left = {0}, right = {0};
    ExprOp op = node->op;
    int integerOnly = op == EX_COMPLEMENT || op == EX_MOD ||
        (op >= EX_BIT_OR && op <= EX_BIT_AND) || op == EX_LSHIFT || op == EX_RSHIFT;
    Xtl_Obj *result = NULL;
    int status = read_number(ip, a, &left);
    if (status == XTL_OK && b) status = read_number(ip, b, &right);
    if (status != XTL_OK) goto done;
    const char *leftError = arithmetic_type_error(&left, integerOnly);
    const char *rightError = b ? arithmetic_type_error(&right, integerOnly) : NULL;
    if (leftError || rightError) {
        const char *type = leftError ? leftError : rightError;
        char code[80];
        snprintf(code, sizeof(code), "ARITH DOMAIN {%s}", type);
        set_error_code(ip, code);
        Xtl_SetError(ip, "cannot use %s \"%s\" as %soperand of \"%.*s\"",
                     type, leftError ? a->bytes : b->bytes,
                     !b ? "" : leftError ? "left " : "right ",
                     (int)node->text.length, node->text.text);
    } else if (left.kind == NUMBER_INT && (!b || right.kind == NUMBER_INT)) {
        mp_int integer;
        mp_err err = mp_init(&integer);
        if (math_error(ip, err) != XTL_OK) goto done;
        if (b) status = integer_binary(ip, op, &left.integer, &right.integer, &integer);
        else if (op == EX_COMPLEMENT) status = math_error(ip, mp_complement(&left.integer, &integer));
        else if (op == EX_NEGATE) status = math_error(ip, mp_neg(&left.integer, &integer));
        else status = math_error(ip, mp_copy(&left.integer, &integer));
        if (status == XTL_OK) result = integer_object(ip, &integer);
        mp_clear(&integer);
    } else {
        double real = number_double(&left);
        if (b) real = real_binary(op, real, number_double(&right));
        else if (op == EX_NEGATE) real = -real;
        result = real_object(ip, real);
    }
done:
    clear_number(&left);
    clear_number(&right);
    return result;
}

int Xtl_EvalArithmetic(Xtl_Interp *ip, char op, Xtl_Obj *a, Xtl_Obj *b,
                       Xtl_Obj **result) {
    ExprOp kind;
    switch (op) {
    case '+': kind = EX_ADD; break;
    case '-': kind = EX_SUB; break;
    case '*': kind = EX_MUL; break;
    case '/': kind = EX_DIV; break;
    case '%': kind = EX_MOD; break;
    case '&': kind = EX_BIT_AND; break;
    case '|': kind = EX_BIT_OR; break;
    case '^': kind = EX_BIT_XOR; break;
    default: return Xtl_SetError(ip, "invalid IL arithmetic operator");
    }
    ExprNode node = {.op = kind, .text = {&op, 1}};
    *result = arithmetic(ip, &node, a, b);
    return *result ? XTL_OK : XTL_ERROR;
}

int Xtl_ExprIntegerTruth(Xtl_Interp *ip, Xtl_Obj *value, int *truth) {
    Number number = {0};
    int status = read_number(ip, value, &number);
    if (status == XTL_OK) {
        if (number.kind != NUMBER_INT)
            status = Xtl_SetError(ip, "expected integer but got \"%s\"", value->bytes);
        else *truth = mp_iszero(&number.integer) != MP_YES;
    }
    clear_number(&number);
    return status;
}

int Xtl_AddIntegers(Xtl_Interp *ip, Xtl_Obj *a, Xtl_Obj *b, Xtl_Obj **result) {
    Number left = {0}, right = {0};
    int status;
    if (!result) return XTL_ERROR;
    *result = NULL;
    if (!ip || !a || !b) return XTL_ERROR;
    status = read_number(ip, a, &left);
    if (status == XTL_OK && left.kind != NUMBER_INT)
        status = Xtl_SetError(ip, "expected integer but got \"%s\"", a->bytes);
    if (status == XTL_OK) status = read_number(ip, b, &right);
    if (status == XTL_OK && right.kind != NUMBER_INT)
        status = Xtl_SetError(ip, "expected integer but got \"%s\"", b->bytes);
    if (status == XTL_OK)
        status = math_error(ip, mp_add(&left.integer, &right.integer, &left.integer));
    if (status == XTL_OK) {
        *result = integer_object(ip, &left.integer);
        if (!*result) status = XTL_ERROR;
    }
    clear_number(&left);
    clear_number(&right);
    return status;
}

static int evaluate_node(ExprParser *, const ExprNode *, int, Xtl_Obj **);

static Xtl_Obj *braced_value(ExprSpan text) {
    const char *p = text.text, *end = p + text.length;
    const char *continuation = memchr(p, '\\', text.length);
    if (!continuation) return Xtl_NewStringObj(p, (int)text.length);
    char *bytes = dt_malloc(text.length + 1), *out = bytes;
    if (!bytes) return NULL;
    while (p < end) {
        const char *next = Xtl_LineContinuationEnd(p, end);
        if (next) {
            *out++ = ' ';
            p = next;
        } else {
            if (*p == '\\' && p + 1 < end) *out++ = *p++;
            *out++ = *p++;
        }
    }
    Xtl_Obj *value = Xtl_NewStringObj(bytes, (int)(out - bytes));
    dt_free(bytes);
    return value;
}

static int substitute_span(Xtl_Interp *ip, ExprSpan text, Xtl_Obj **result) {
    Xtl_WordSeg segment = {.kind = WORD_QUOTED, .text = (char *)text.text,
                           .len = text.length, .loc = {.line = ip->errorLine}};
    Xtl_Word word = {.segs = &segment, .nsegs = 1};
    char *bytes;
    int length;
    int status = Xtl_SubstWordCopy(ip, &word, &bytes, &length);
    if (status != XTL_OK) return status;
    *result = Xtl_NewStringObj(bytes, length);
    dt_free(bytes);
    return *result ? XTL_OK : Xtl_SetError(ip, "out of memory");
}

static int evaluate_variable(Xtl_Interp *ip, const ExprNode *node, Xtl_Obj **result) {
    Xtl_Obj *index = NULL;
    int status = XTL_OK;
    char *name = dt_strndup(node->text.text, node->text.length);
    if (!name) return Xtl_SetError(ip, "out of memory");
    if (node->index.text) status = substitute_span(ip, node->index, &index);
    if (status == XTL_OK) {
        *result = Xtl_GetVar2Ex(ip, name, index ? index->bytes : NULL, XTL_LEAVE_ERR_MSG);
        if (*result) Xtl_IncrRefCount(*result);
        else {
            Xtl_SetResultStr(ip, ip->errorMsg);
            status = XTL_ERROR;
        }
    }
    Xtl_DecrRefCount(index);
    dt_free(name);
    return status;
}

static void capture_result(Xtl_Interp *ip, Xtl_Obj *saved, int line, int status,
                           Xtl_Obj **result) {
    if (status == XTL_OK) {
        *result = Xtl_GetObjResult(ip);
        Xtl_IncrRefCount(*result);
        Xtl_SetObjResult(ip, saved);
        ip->errorLine = line;
    }
    Xtl_DecrRefCount(saved);
}

static int evaluate_command(Xtl_Interp *ip, ExprSpan script, Xtl_Obj **result) {
    Xtl_Obj *saved = Xtl_GetObjResult(ip);
    int line = ip->errorLine;
    Xtl_IncrRefCount(saved);
    int status = Xtl_EvalText(ip, script.text, script.length, line > 0 ? line : 1);
    capture_result(ip, saved, line, status, result);
    return status;
}

static int evaluate_function(ExprParser *parser, const ExprNode *node, int depth,
                             Xtl_Obj **result) {
    Xtl_Interp *ip = parser->ip;
    const ExprNode *arg;
    CommandEntry *entry = NULL;
    int count = 1, argc = 1;
    int status = XTL_OK;
    for (arg = node->left; arg; arg = arg->nextArg) ++count;
    Xtl_Obj **argv = dt_calloc((size_t)count, sizeof(*argv));
    if (!argv) return Xtl_SetError(ip, "out of memory");
    argv[0] = Xtl_ObjPrintf("tcl::mathfunc::%.*s", (int)node->text.length, node->text.text);
    if (!argv[0]) status = Xtl_SetError(ip, "out of memory");
    for (arg = node->left; arg && status == XTL_OK; arg = arg->nextArg)
        status = evaluate_node(parser, arg, depth + 1, &argv[argc++]);
    if (status == XTL_OK) {
        Xtl_CommandLookup(ip, argv[0]->bytes, &entry);
        if (!entry) {
            Xtl_Obj *global = Xtl_ObjPrintf("::%s", argv[0]->bytes);
            if (!global) status = Xtl_SetError(ip, "out of memory");
            else {
                Xtl_CommandLookup(ip, global->bytes, &entry);
                if (entry) {
                    Xtl_DecrRefCount(argv[0]);
                    argv[0] = global;
                } else Xtl_DecrRefCount(global);
            }
        }
    }
    if (status == XTL_OK) {
        Xtl_Obj *saved = Xtl_GetObjResult(ip);
        int line = ip->errorLine;
        Xtl_IncrRefCount(saved);
        Xtl_ResetResult(ip);
        status = Xtl_InvokeObjv(ip, count, argv);
        capture_result(ip, saved, line, status, result);
    }
    for (int i = 0; i < argc; ++i) Xtl_DecrRefCount(argv[i]);
    dt_free(argv);
    return status;
}

static int evaluate_node(ExprParser *parser, const ExprNode *node, int depth,
                         Xtl_Obj **result) {
    Xtl_Interp *ip = parser->ip;
    Xtl_Obj *left = NULL, *right = NULL;
    int status = XTL_OK, truth;
    ExprOp op = node->op;
    *result = NULL;
    if (depth >= EXPR_DEPTH_LIMIT) return Xtl_SetError(ip, "expression nested too deeply");
    switch (op) {
        case EX_LITERAL:
            *result = Xtl_NewStringObj(node->text.text, (int)node->text.length);
            break;
        case EX_BRACED:
            *result = braced_value(node->text);
            break;
        case EX_QUOTED:
            return substitute_span(ip, node->text, result);
        case EX_VARIABLE:
            return evaluate_variable(ip, node, result);
        case EX_COMMAND:
            return evaluate_command(ip, node->text, result);
        case EX_FUNCTION:
            return evaluate_function(parser, node, depth, result);
        default:
            status = evaluate_node(parser, node->left, depth + 1, &left);
            if (status != XTL_OK) break;
            if (op == EX_NOT || op == EX_OR || op == EX_AND || op == EX_CONDITIONAL) {
                status = expression_boolean(ip, left, &truth);
                if (status != XTL_OK) break;
                if (op == EX_CONDITIONAL) {
                    status = evaluate_node(parser, truth ? node->right : node->other,
                                           depth + 1, result);
                    break;
                }
                if (op == EX_NOT) truth = !truth;
                if ((op == EX_AND && truth) || (op == EX_OR && !truth)) {
                    status = evaluate_node(parser, node->right, depth + 1, &right);
                    if (status == XTL_OK) status = expression_boolean(ip, right, &truth);
                }
                if (status == XTL_OK) *result = Xtl_NewIntObj(truth);
                break;
            }
            if (node->right) status = evaluate_node(parser, node->right, depth + 1, &right);
            if (status != XTL_OK) break;
            if (op == EX_IN || op == EX_NI) *result = contains_value(ip, op, left, right);
            else if (op >= EX_EQ && op <= EX_STR_GE)
                *result = compare_values(ip, op, left, right);
            else *result = arithmetic(ip, node, left, right);
            break;
    }
    Xtl_DecrRefCount(left);
    Xtl_DecrRefCount(right);
    if (status != XTL_OK) return status;
    if (*result) return XTL_OK;
    return ip->errorMsg[0] ? XTL_ERROR : Xtl_SetError(ip, "out of memory");
}

static int evaluate_expression(Xtl_Interp *ip, const char *source, size_t length,
                               Xtl_Obj **result) {
    ExprParser parser = {.ip = ip, .source = source, .cursor = source,
                          .end = source + length};
    ExprNode *root = parse_expression(&parser, 0, 0);
    *result = NULL;
    skip_space(&parser);
    if (parser.status == XTL_OK && parser.cursor != parser.end)
        syntax_error(&parser, "unexpected token");
    if (parser.status == XTL_OK && root)
        parser.status = evaluate_node(&parser, root, 0, result);
    free_expression(&parser);
    return parser.status;
}

static Xtl_Obj *canonical_number(Xtl_Interp *ip, Xtl_Obj *value) {
    Number number = {0};
    Xtl_Obj *result = NULL;
    if (read_number(ip, value, &number) == XTL_OK) {
        if (number.kind == NUMBER_INT) result = integer_object(ip, &number.integer);
        else if (number.kind == NUMBER_DOUBLE) result = real_object(ip, number.real);
        else {
            result = value;
            Xtl_IncrRefCount(result);
        }
    }
    clear_number(&number);
    return result;
}

int Xtl_ExprEvalObj(Xtl_Interp *ip, Xtl_Obj *expr, Xtl_Obj **result) {
    Xtl_Obj *value;
    int status;
    if (result) *result = NULL;
    if (!ip) return XTL_ERROR;
    Tcl_Preserve(ip);
    Xtl_IncrRefCount(expr);
    int length;
    const char *script = Xtl_GetStringFromObj(expr, &length);
    status = evaluate_expression(ip, script, (size_t)length, &value);
    Xtl_DecrRefCount(expr);
    if (status == XTL_OK) {
        Xtl_Obj *canonical = canonical_number(ip, value);
        Xtl_DecrRefCount(value);
        if (!canonical) status = XTL_ERROR;
        else if (result) *result = canonical;
        else Xtl_DecrRefCount(canonical);
    }
    Tcl_Release(ip);
    return status;
}

int Xtl_ExprObj(Xtl_Interp *ip, Xtl_Obj *expr, Xtl_Obj **result) {
    return Xtl_ExprEvalObj(ip, expr, result);
}

int Xtl_ExprLong(Xtl_Interp *ip, const char *expr, long *out) {
    Xtl_Obj *value = NULL;
    Number number = {0};
    int status;
    if (!ip || !expr || !out) return XTL_ERROR;
    if (!*expr) { *out = 0; return XTL_OK; }
    Tcl_Preserve(ip);
    status = evaluate_expression(ip, expr, strlen(expr), &value);
    if (status == XTL_OK) status = read_number(ip, value, &number);
    if (status == XTL_OK && number.kind == NUMBER_DOUBLE && isfinite(number.real)) {
        mp_err err = mp_init(&number.integer);
        if (err == MP_OKAY) {
            number.kind = NUMBER_INT;
            err = mp_set_double(&number.integer, number.real);
        }
        status = math_error(ip, err);
    }
    if (status == XTL_OK) {
        if (number.kind != NUMBER_INT)
            status = Xtl_SetError(ip, "expected integer but got \"%s\"", value->bytes);
        else if (!integer_fits_long(&number.integer))
            status = Xtl_SetError(ip, "integer value too large to represent");
        else *out = mp_get_l(&number.integer);
    }
    clear_number(&number);
    Xtl_DecrRefCount(value);
    Tcl_Release(ip);
    return status;
}

int Xtl_ExprDouble(Xtl_Interp *ip, const char *expr, double *out) {
    Xtl_Obj *value = NULL;
    Number number = {0};
    int status;
    if (!ip || !expr || !out) return XTL_ERROR;
    if (!*expr) { *out = 0.0; return XTL_OK; }
    Tcl_Preserve(ip);
    status = evaluate_expression(ip, expr, strlen(expr), &value);
    if (status == XTL_OK) status = read_number(ip, value, &number);
    if (status == XTL_OK) {
        if (number.kind == NUMBER_NONE)
            status = Xtl_SetError(ip, "expected number but got \"%s\"", value->bytes);
        else if (number.kind == NUMBER_DOUBLE && isnan(number.real))
            status = Xtl_SetError(ip, "floating point value is Not a Number");
        else *out = number_double(&number);
    }
    clear_number(&number);
    Xtl_DecrRefCount(value);
    Tcl_Release(ip);
    return status;
}

int Xtl_ExprBoolean(Xtl_Interp *ip, const char *expr, int *out) {
    Xtl_Obj *value = NULL;
    int status;
    if (!ip || !expr || !out) return XTL_ERROR;
    if (!*expr) { *out = 0; return XTL_OK; }
    Tcl_Preserve(ip);
    status = evaluate_expression(ip, expr, strlen(expr), &value);
    if (status == XTL_OK) status = expression_boolean(ip, value, out);
    Xtl_DecrRefCount(value);
    Tcl_Release(ip);
    return status;
}

typedef enum {
    MATH_REAL, MATH_ABS, MATH_BOOL, MATH_INTEGER, MATH_WIDE, MATH_ROUND,
    MATH_ISQRT, MATH_MIN, MATH_MAX, MATH_LDEXP, MATH_RAND, MATH_SRAND,
    MATH_FINITE, MATH_INF, MATH_NAN, MATH_NORMAL, MATH_SUBNORMAL,
    MATH_UNORDERED, MATH_SIGNBIT
} MathKind;

typedef struct {
    const char *name;
    MathKind kind;
    int arity;
    double (*unary)(double);
    double (*binary)(double, double);
    double (*ternary)(double, double, double);
} MathFunction;

#define REAL1(name, f) {#name, MATH_REAL, 1, .unary = f}
#define REAL2(name, f) {#name, MATH_REAL, 2, .binary = f}
static const MathFunction mathFunctions[] = {
    REAL1(acos, acos), REAL1(acosh, acosh), REAL1(asin, asin), REAL1(asinh, asinh),
    REAL1(atan, atan), REAL2(atan2, atan2), REAL1(atanh, atanh), REAL1(cbrt, cbrt),
    REAL1(ceil, ceil), REAL2(copysign, copysign), REAL1(cos, cos), REAL1(cosh, cosh),
    REAL2(dim, fdim), REAL1(erf, erf), REAL1(erfc, erfc), REAL1(exp, exp),
    REAL1(exp2, exp2), REAL1(expm1, expm1), REAL1(floor, floor), REAL2(fmod, fmod),
    {"fma", MATH_REAL, 3, .ternary = fma}, REAL1(gamma, tgamma),
    REAL2(hypot, hypot), REAL1(lgamma, lgamma), REAL1(log, log), REAL1(log10, log10),
    REAL1(log1p, log1p), REAL1(log2, log2), REAL1(logb, logb),
    REAL2(nextafter, nextafter), REAL2(pow, pow), REAL2(remainder, remainder),
    REAL1(sin, sin), REAL1(sinh, sinh), REAL1(sqrt, sqrt), REAL1(tan, tan),
    REAL1(tanh, tanh), REAL1(trunc, trunc),
    {.name = "abs", .kind = MATH_ABS, .arity = 1},
    {.name = "bool", .kind = MATH_BOOL, .arity = 1},
    {.name = "double", .kind = MATH_REAL, .arity = 1},
    {.name = "entier", .kind = MATH_INTEGER, .arity = 1},
    {.name = "int", .kind = MATH_INTEGER, .arity = 1},
    {.name = "wide", .kind = MATH_WIDE, .arity = 1},
    {.name = "round", .kind = MATH_ROUND, .arity = 1},
    {.name = "isqrt", .kind = MATH_ISQRT, .arity = 1},
    {.name = "min", .kind = MATH_MIN, .arity = -1},
    {.name = "max", .kind = MATH_MAX, .arity = -1},
    {.name = "ldexp", .kind = MATH_LDEXP, .arity = 2},
    {.name = "rand", .kind = MATH_RAND, .arity = 0},
    {.name = "srand", .kind = MATH_SRAND, .arity = 1},
    {.name = "isfinite", .kind = MATH_FINITE, .arity = 1},
    {.name = "isinf", .kind = MATH_INF, .arity = 1},
    {.name = "isnan", .kind = MATH_NAN, .arity = 1},
    {.name = "isnormal", .kind = MATH_NORMAL, .arity = 1},
    {.name = "issubnormal", .kind = MATH_SUBNORMAL, .arity = 1},
    {.name = "isunordered", .kind = MATH_UNORDERED, .arity = 2},
    {.name = "signbit", .kind = MATH_SIGNBIT, .arity = 1}
};
#undef REAL1
#undef REAL2

static int require_number(Xtl_Interp *ip, Xtl_Obj *value, Number *number) {
    int status = read_number(ip, value, number);
    if (status == XTL_OK && number->kind == NUMBER_NONE)
        status = Xtl_SetError(ip, "expected number but got \"%s\"", value->bytes);
    return status;
}

static Xtl_Obj *math_extreme(Xtl_Interp *ip, MathKind kind, int argc, Xtl_Obj *const *argv) {
    Number best = {0};
    int status = require_number(ip, argv[0], &best);
    for (int i = 1; i < argc && status == XTL_OK; ++i) {
        Number value = {0};
        int order, unordered;
        status = require_number(ip, argv[i], &value);
        if (status == XTL_OK) status = compare_numbers(ip, &value, &best, &order, &unordered);
        if (status == XTL_OK && unordered)
            status = Xtl_SetError(ip, "floating point value is Not a Number");
        if (status == XTL_OK && (kind == MATH_MIN ? order < 0 : order > 0)) {
            clear_number(&best);
            best = value;
            value.kind = NUMBER_NONE;
        }
        clear_number(&value);
    }
    Xtl_Obj *result = NULL;
    if (status == XTL_OK && best.kind == NUMBER_DOUBLE && isnan(best.real))
        status = Xtl_SetError(ip, "floating point value is Not a Number");
    if (status == XTL_OK)
        result = best.kind == NUMBER_INT ? integer_object(ip, &best.integer)
                                         : real_object(ip, best.real);
    clear_number(&best);
    return result;
}

static Xtl_Obj *math_integral(Xtl_Interp *ip, MathKind kind, Number *number) {
    mp_int *value = &number->integer;
    mp_err status = MP_OKAY;
    if (kind == MATH_ISQRT &&
        (number->kind == NUMBER_DOUBLE ? number->real < 0.0 : mp_isneg(value) == MP_YES)) {
        Xtl_SetError(ip, "square root of negative argument");
        return NULL;
    }
    if (number->kind == NUMBER_DOUBLE) {
        if (!isfinite(number->real)) {
            Xtl_SetError(ip, "integer value too large to represent");
            return NULL;
        }
        status = mp_init(value);
        if (math_error(ip, status) != XTL_OK) return NULL;
        number->kind = NUMBER_INT;
        status = mp_set_double(value, kind == MATH_ROUND ? round(number->real) : number->real);
    }
    if (status == MP_OKAY) {
        if (kind == MATH_WIDE) mp_set_i64(value, mp_get_i64(value));
        else if (kind == MATH_ISQRT) status = mp_sqrt(value, value);
    }
    return math_error(ip, status) == XTL_OK ? integer_object(ip, value) : NULL;
}

static void delete_random_seed(void *data, Tcl_Interp *ip) {
    (void)ip;
    dt_free(data);
}

static Xtl_Obj *math_random(Xtl_Interp *ip, const Number *initial) {
    static const char key[] = "Xtl::math::randomSeed";
    static const uint32_t modulus = UINT32_C(2147483647);
    uint32_t *seed = Tcl_GetAssocData(ip, key, NULL);
    if (!seed) {
        struct timespec now = {0};
        seed = dt_malloc(sizeof(*seed));
        if (!seed) {
            Xtl_SetError(ip, "out of memory");
            return NULL;
        }
        timespec_get(&now, TIME_UTC);
        *seed = (uint32_t)now.tv_sec ^ (uint32_t)now.tv_nsec ^ (uint32_t)(uintptr_t)ip;
        Tcl_SetAssocData(ip, key, delete_random_seed, seed);
    }
    if (initial) *seed = (uint32_t)mp_get_i64(&initial->integer);
    *seed &= modulus;
    if (*seed == 0 || *seed == modulus) *seed ^= UINT32_C(123459876);
    *seed = (uint32_t)((UINT64_C(16807) * *seed) % modulus);
    return real_object(ip, (double)*seed * (1.0 / modulus));
}

static Xtl_Obj *math_fixed(Xtl_Interp *ip, const MathFunction *fn, Xtl_Obj *const *argv) {
    Number numbers[3] = {0};
    Xtl_Obj *result = NULL;
    double x, y = 0;
    if (fn->kind == MATH_BOOL) {
        int truth;
        if (expression_boolean(ip, argv[0], &truth) == XTL_OK) result = Xtl_NewIntObj(truth);
        return result;
    }
    if (fn->kind == MATH_RAND) return math_random(ip, NULL);
    for (int i = 0; i < fn->arity; ++i)
        if (require_number(ip, argv[i], &numbers[i]) != XTL_OK) goto done;
    x = number_double(&numbers[0]);
    if (fn->arity >= 2) y = number_double(&numbers[1]);
    switch (fn->kind) {
        case MATH_ABS:
            if (numbers[0].kind == NUMBER_INT) {
                if (math_error(ip, mp_abs(&numbers[0].integer, &numbers[0].integer)) == XTL_OK)
                    result = integer_object(ip, &numbers[0].integer);
            } else if (isnan(x)) Xtl_SetError(ip, "floating point value is Not a Number");
            else result = real_object(ip, fabs(x));
            break;
        case MATH_INTEGER: case MATH_WIDE: case MATH_ROUND: case MATH_ISQRT:
            result = math_integral(ip, fn->kind, &numbers[0]);
            break;
        case MATH_REAL:
            if (fn->unary) x = fn->unary(x);
            else if (fn->binary) x = fn->binary(x, y);
            else if (fn->ternary) x = fn->ternary(x, y, number_double(&numbers[2]));
            result = real_object(ip, x);
            break;
        case MATH_LDEXP:
            if (numbers[1].kind != NUMBER_INT)
                Xtl_SetError(ip, "expected integer but got \"%s\"", argv[1]->bytes);
            else if (!integer_fits_long(&numbers[1].integer) || y < INT_MIN || y > INT_MAX)
                Xtl_SetError(ip, "integer value too large to represent");
            else result = real_object(ip, ldexp(x, (int)y));
            break;
        case MATH_SRAND:
            if (numbers[0].kind != NUMBER_INT)
                Xtl_SetError(ip, "expected integer but got \"%s\"", argv[0]->bytes);
            else result = math_random(ip, &numbers[0]);
            break;
        case MATH_FINITE: result = Xtl_NewIntObj(numbers[0].kind == NUMBER_INT || isfinite(x)); break;
        case MATH_INF: result = Xtl_NewIntObj(numbers[0].kind != NUMBER_INT && isinf(x)); break;
        case MATH_NAN: result = Xtl_NewIntObj(isnan(x) != 0); break;
        case MATH_NORMAL:
            result = Xtl_NewIntObj(numbers[0].kind == NUMBER_INT ?
                                   mp_iszero(&numbers[0].integer) != MP_YES : isnormal(x) != 0);
            break;
        case MATH_SUBNORMAL: result = Xtl_NewIntObj(fpclassify(x) == FP_SUBNORMAL); break;
        case MATH_UNORDERED: result = Xtl_NewIntObj(isunordered(x, y) != 0); break;
        case MATH_SIGNBIT: result = Xtl_NewIntObj(signbit(x) != 0); break;
        default: break;
    }
done:
    for (size_t i = 0; i < sizeof(numbers) / sizeof(*numbers); ++i) clear_number(&numbers[i]);
    return result;
}

static int math_command(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    const MathFunction *fn = data;
    int argc = objc - 1;
    Xtl_Obj *result;
    if (fn->arity >= 0 ? argc != fn->arity : argc < 1) {
        const char *args = fn->arity < 0 ? " arg ?arg ...?" : fn->arity == 0 ? "" :
                           fn->arity == 1 ? " arg" : fn->arity == 2 ? " x y" : " x y z";
        return Xtl_SetError(ip, "wrong # args: should be \"%s%s\"", objv[0]->bytes, args);
    }
    if (fn->arity < 0) result = math_extreme(ip, fn->kind, argc, objv + 1);
    else result = math_fixed(ip, fn, objv + 1);
    if (!result) return ip->errorMsg[0] ? XTL_ERROR : Xtl_SetError(ip, "out of memory");
    Xtl_SetObjResult(ip, result);
    Xtl_DecrRefCount(result);
    return XTL_OK;
}

int Xtl_RegisterMathFunctions(Xtl_Interp *ip) {
    for (size_t i = 0; i < sizeof(mathFunctions) / sizeof(*mathFunctions); ++i) {
        const MathFunction *fn = &mathFunctions[i];
        char name[64];
        snprintf(name, sizeof(name), "::tcl::mathfunc::%s", fn->name);
        if (Xtl_CreateObjCommand(ip, name, math_command, (void *)fn, NULL) != XTL_OK)
            return XTL_ERROR;
    }
    return XTL_OK;
}
