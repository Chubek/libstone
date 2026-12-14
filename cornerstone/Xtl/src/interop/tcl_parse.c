/* Tcl parse tokens refer to the caller's input, not the frontend's copied AST. */
#include "tcl.h"
#include "../compiler/expr.h"
#include "../frontend/syntax.h"
#include "../runtime/internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static void init(Tcl_Parse *p, Tcl_Interp *ip, const char *s, Tcl_Size n) {
    p->tokenPtr = p->staticTokens;
    p->numTokens = 0;
    p->tokensAvailable = NUM_STATIC_TOKENS;
    p->errorType = TCL_PARSE_SUCCESS;
    p->incomplete = 0;
    p->string = s;
    p->end = s + (n < 0 ? strlen(s) : (size_t)n);
    p->interp = ip;
    p->term = s;
}

void Tcl_FreeParse(Tcl_Parse *p) {
    if (p->tokenPtr && p->tokenPtr != p->staticTokens) free(p->tokenPtr);
    p->tokenPtr = p->staticTokens;
    p->numTokens = 0;
    p->tokensAvailable = NUM_STATIC_TOKENS;
}

static int fail(Tcl_Parse *p, const char *message, int type, const char *at) {
    p->errorType = type;
    p->incomplete = type >= TCL_PARSE_MISSING_BRACE && type <= TCL_PARSE_MISSING_VAR_BRACE;
    p->term = at;
    if (p->interp) Tcl_SetObjResult(p->interp, Tcl_NewStringObj(message, -1));
    Tcl_FreeParse(p);
    return TCL_ERROR;
}

static int add(Tcl_Parse *p, int type, const char *s, const char *e) {
    if (p->numTokens == p->tokensAvailable) {
        size_t n = (size_t)p->tokensAvailable;
        if (n > SIZE_MAX / 2 / sizeof(Tcl_Token) || n > (size_t)TCL_SIZE_MAX / 2)
            return fail(p, "too many parse tokens", TCL_PARSE_SYNTAX, s);
        Tcl_Token *v = malloc(n * 2 * sizeof(*v));
        if (!v) return fail(p, "out of memory", TCL_PARSE_SYNTAX, s);
        memcpy(v, p->tokenPtr, n * sizeof(*v));
        if (p->tokenPtr != p->staticTokens) free(p->tokenPtr);
        p->tokenPtr = v;
        p->tokensAvailable *= 2;
    }
    p->tokenPtr[p->numTokens++] = (Tcl_Token){type, s, e - s, 0};
    return TCL_OK;
}

static int parts(Tcl_Parse *, const char *, const char *);

static const char *decode_backslash(const char *s, const char *end,
                                    char bytes[4], size_t *length) {
    if (end - s > 1 && (unsigned char)s[1] >= 0x80) {
        char input[5] = {0};
        size_t available = (size_t)(end - s - 1);
        if (available > sizeof(input) - 1) available = sizeof(input) - 1;
        memcpy(input, s + 1, available);
        int ch;
        Tcl_Size consumed = Tcl_UtfToUniChar(input, &ch);
        *length = (size_t)Tcl_UniCharToUtf(ch, bytes);
        return s + 1 + consumed;
    }
    return Xtl_DecodeBackslash(s, end, bytes, length);
}

static int scan_error_type(const char *message) {
    int type = TCL_PARSE_SYNTAX;
    if (!strcmp(message, "missing close-brace for variable name"))
        type = TCL_PARSE_MISSING_VAR_BRACE;
    else if (!strcmp(message, "missing close-brace"))
        type = TCL_PARSE_MISSING_BRACE;
    else if (!strcmp(message, "missing )"))
        type = TCL_PARSE_MISSING_PAREN;
    else if (!strcmp(message, "missing close-bracket"))
        type = TCL_PARSE_MISSING_BRACKET;
    else if (!strcmp(message, "missing \""))
        type = TCL_PARSE_MISSING_QUOTE;
    else if (!strcmp(message, "extra characters after close-brace"))
        type = TCL_PARSE_BRACE_EXTRA;
    else if (!strcmp(message, "extra characters after close-quote"))
        type = TCL_PARSE_QUOTE_EXTRA;
    return type;
}

static int fail_scan(Tcl_Parse *p, const char *message, const char *start) {
    return fail(p, message, scan_error_type(message), start);
}

static int variable(Tcl_Parse *p, const char *s, const Xtl_VarSpan *v) {
    if (!v->name) return add(p, TCL_TOKEN_TEXT, s, v->end);
    Tcl_Size i = p->numTokens;
    if (add(p, TCL_TOKEN_VARIABLE, s, v->end) != TCL_OK ||
        add(p, TCL_TOKEN_TEXT, v->name, v->name + v->nameLen) != TCL_OK) return TCL_ERROR;
    if (v->index && parts(p, v->index, v->index + v->indexLen) != TCL_OK) return TCL_ERROR;
    p->tokenPtr[i].numComponents = p->numTokens - i - 1;
    return TCL_OK;
}

static int parts(Tcl_Parse *p, const char *s, const char *end) {
    const char *q = s, *text = s;
    Tcl_Size before = p->numTokens;
    while (q < end) {
        if (*q && *q != '\\' && *q != '$' && *q != '[') { q++; continue; }
        Xtl_VarSpan v;
        if (*q == '$') {
            const char *err = Xtl_ScanVariable(q, end, &v);
            if (err) return fail_scan(p, err, q);
        }
        if (q > text && add(p, TCL_TOKEN_TEXT, text, q) != TCL_OK) return TCL_ERROR;
        if (!*q || (*q == '\\' && (end - q == 1 || q[1] == '\0'))) {
            if (add(p, TCL_TOKEN_TEXT, q, q + 1) != TCL_OK) return TCL_ERROR;
            q++;
        } else if (*q == '\\') {
            char bytes[4]; size_t len;
            const char *next = decode_backslash(q, end, bytes, &len);
            if (add(p, TCL_TOKEN_BS, q, next) != TCL_OK) return TCL_ERROR;
            q = next;
        } else if (*q == '$') {
            if (variable(p, q, &v) != TCL_OK) return TCL_ERROR;
            q = v.end;
        } else {
            const char *next;
            const char *err = Xtl_ScanBracket(q, end, &next, NULL);
            if (err) return fail_scan(p, err, q);
            if (add(p, TCL_TOKEN_COMMAND, q, next) != TCL_OK) return TCL_ERROR;
            q = next;
        }
        text = q;
    }
    if (q > text || p->numTokens == before)
        return add(p, TCL_TOKEN_TEXT, text, q);
    return TCL_OK;
}

static int braces(Tcl_Parse *p, const char *s, const char *end, const char **next) {
    const char *errorAt;
    const char *error = Xtl_ScanExprWord(s, end, next, &errorAt);
    if (error) return fail_scan(p, error, errorAt);
    const char *close = *next - 1;
    const char *q = s + 1, *text = q;
    Tcl_Size before = p->numTokens;
    while ((q = memchr(q, '\\', (size_t)(close - q))) != NULL) {
        const char *cont = Xtl_LineContinuationEnd(q, close);
        if (cont) {
            if (q > text && add(p, TCL_TOKEN_TEXT, text, q) != TCL_OK) return TCL_ERROR;
            if (add(p, TCL_TOKEN_BS, q, cont) != TCL_OK) return TCL_ERROR;
            q = text = cont;
        } else q += 2;
    }
    if (close > text || p->numTokens == before) return add(p, TCL_TOKEN_TEXT, text, close);
    return TCL_OK;
}

static int quoted(Tcl_Parse *p, const char *s, const char *end, const char **next) {
    const char *q = s + 1;
    while (q < end) {
        if (*q == '"') {
            if (parts(p, s + 1, q) != TCL_OK) return TCL_ERROR;
            *next = q + 1;
            return TCL_OK;
        }
        if (*q == '\\') {
            char b[4]; size_t n;
            q = decode_backslash(q, end, b, &n);
        } else if (*q == '$') {
            Xtl_VarSpan v;
            const char *err = Xtl_ScanVariable(q, end, &v);
            if (err) return fail_scan(p, err, q);
            q = v.end;
        } else if (*q == '[') {
            const char *nextBracket;
            const char *err = Xtl_ScanBracket(q, end, &nextBracket, NULL);
            if (err) return fail_scan(p, err, q);
            q = nextBracket;
        } else q++;
    }
    return fail(p, "missing \"", TCL_PARSE_MISSING_QUOTE, s);
}

int Tcl_ParseBraces(Tcl_Interp *ip, const char *s, Tcl_Size n, Tcl_Parse *p,
                    int append, const char **term) {
    if (!append) init(p, ip, s, n);
    const char *next, *end = s + (n < 0 ? strlen(s) : (size_t)n);
    if (s == end || *s != '{') return fail(p, "expected open brace", TCL_PARSE_SYNTAX, s);
    if (braces(p, s, end, &next) != TCL_OK) return TCL_ERROR;
    if (term) *term = next;
    return TCL_OK;
}

int Tcl_ParseQuotedString(Tcl_Interp *ip, const char *s, Tcl_Size n, Tcl_Parse *p,
                          int append, const char **term) {
    if (!append) init(p, ip, s, n);
    const char *next, *end = s + (n < 0 ? strlen(s) : (size_t)n);
    if (s == end || *s != '"') return fail(p, "expected open quote", TCL_PARSE_SYNTAX, s);
    if (quoted(p, s, end, &next) != TCL_OK) return TCL_ERROR;
    if (term) *term = next;
    return TCL_OK;
}

int Tcl_ParseVarName(Tcl_Interp *ip, const char *s, Tcl_Size n, Tcl_Parse *p, int append) {
    if (!append) init(p, ip, s, n);
    const char *end = s + (n < 0 ? strlen(s) : (size_t)n);
    if (s == end || *s != '$') return fail(p, "expected dollar sign", TCL_PARSE_SYNTAX, s);
    Xtl_VarSpan v;
    const char *err = Xtl_ScanVariable(s, end, &v);
    if (err) return fail_scan(p, err, s);
    return variable(p, s, &v);
}

static int space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f';
}

typedef struct {
    Tcl_Parse *parse;
    Tcl_Size enclosing;
} ExprTokens;

static int emit_expr_word(Tcl_Parse *p, const char *start, const char *end) {
    Tcl_Size first = p->numTokens;
    const char *next;
    switch (*start) {
    case '{':
        if (braces(p, start, end, &next) != TCL_OK) return TCL_ERROR;
        break;
    case '"':
        if (parts(p, start + 1, end - 1) != TCL_OK) return TCL_ERROR;
        break;
    case '$': {
        Xtl_VarSpan v;
        const char *error = Xtl_ScanVariable(start, end, &v);
        if (error) return fail_scan(p, error, start);
        return variable(p, start, &v);
    }
    default:
        return add(p, TCL_TOKEN_COMMAND, start, end);
    }
    Tcl_Size count = p->numTokens - first;
    if (p->tokenPtr[first].numComponents == count - 1) return TCL_OK;
    /* A single substitution is the operand itself; multiple pieces are
     * concatenated under a WORD token, which includes both delimiters. */
    if (add(p, TCL_TOKEN_WORD, start, end) != TCL_OK) return TCL_ERROR;
    Tcl_Token word = p->tokenPtr[p->numTokens - 1];
    word.numComponents = count;
    memmove(p->tokenPtr + first + 1, p->tokenPtr + first, (size_t)count * sizeof(word));
    p->tokenPtr[first] = word;
    return TCL_OK;
}

static int emit_expr_token(void *data, Xtl_ExprToken type, const char *start, const char *end) {
    ExprTokens *tokens = data;
    Tcl_Parse *p = tokens->parse;
    switch (type) {
    case XTL_EXPR_ENTER: {
        Tcl_Size index = p->numTokens;
        if (add(p, TCL_TOKEN_SUB_EXPR, start, end) != TCL_OK) return TCL_ERROR;
        /* Until this subtree ends, the field links to the enclosing one. */
        p->tokenPtr[index].numComponents = tokens->enclosing;
        tokens->enclosing = index;
        return TCL_OK;
    }
    case XTL_EXPR_LEAVE: {
        Tcl_Size index = tokens->enclosing;
        tokens->enclosing = p->tokenPtr[index].numComponents;
        p->tokenPtr[index].numComponents = p->numTokens - index - 1;
        return TCL_OK;
    }
    case XTL_EXPR_OPERATOR:
        return add(p, TCL_TOKEN_OPERATOR, start, end);
    case XTL_EXPR_LITERAL:
        return add(p, TCL_TOKEN_TEXT, start, end);
    case XTL_EXPR_WORD:
        return emit_expr_word(p, start, end);
    }
    return TCL_ERROR;
}

static void append_error_span(Tcl_DString *string, const char *start, const char *end) {
    while (start < end) {
        const char *nul = memchr(start, '\0', (size_t)(end - start));
        if (!nul) {
            Tcl_DStringAppend(string, start, end - start);
            return;
        }
        Tcl_DStringAppend(string, start, nul - start);
        start = nul + 1;
    }
}

static void expr_parse_error(void *data, Xtl_ExprError kind, const char *message,
                             const char *start, const char *end) {
    ExprTokens *tokens = data;
    Tcl_Parse *p = tokens->parse;
    const char *code = NULL;
    const char *radix = NULL;
    int mark = 0, bareword = 0;
    switch (kind) {
    case XTL_EXPR_EMPTY_GROUP:
        mark = 1;
        /* fall through */
    case XTL_EXPR_EMPTY:
        code = "EMPTY";
        break;
    case XTL_EXPR_OPEN:
        p->errorType = TCL_PARSE_MISSING_PAREN;
        code = "UNBALANCED";
        break;
    case XTL_EXPR_FIRST_ARG:
        mark = 1;
        code = "UNBALANCED";
        break;
    case XTL_EXPR_CLOSE:
        if (start < p->end) end = start + 1;
        code = "UNBALANCED";
        break;
    case XTL_EXPR_MISSING:
        mark = 1;
        code = "MISSING";
        break;
    case XTL_EXPR_COMMA:
        end = start + 1;
        /* fall through */
    case XTL_EXPR_COLON:
        code = "SURPRISE";
        break;
    case XTL_EXPR_PARTOP:
        code = "PARTOP";
        break;
    case XTL_EXPR_BADCHAR:
        code = "BADCHAR";
        break;
    case XTL_EXPR_BAREWORD:
        code = "BAREWORD";
        bareword = 1;
        break;
    case XTL_EXPR_BAD_BINARY:
    case XTL_EXPR_BAD_OCTAL:
        p->errorType = TCL_PARSE_BAD_NUMBER;
        code = "BADNUMBER";
        bareword = 1;
        radix = kind == XTL_EXPR_BAD_BINARY ? "BINARY" : "OCTAL";
        break;
    case XTL_EXPR_SUBSTITUTION:
        p->errorType = scan_error_type(message);
        p->term = start;
        if (p->errorType >= TCL_PARSE_MISSING_BRACE && p->errorType <= TCL_PARSE_MISSING_VAR_BRACE) {
            code = "UNBALANCED";
            if (start < p->end) end = start + 1;
        }
        break;
    case XTL_EXPR_LIMIT:
        code = "LIMIT";
        break;
    }
    if (p->errorType == TCL_PARSE_SUCCESS) p->errorType = TCL_PARSE_SYNTAX;
    if (!p->interp) return;
    if (code) Tcl_SetErrorCode(p->interp, "TCL", "PARSE", "EXPR", code, radix, NULL);

    Tcl_DString result, word;
    Tcl_DStringInit(&result);
    Tcl_DStringInit(&word);
    if (bareword) {
        if (end - start > 24) {
            append_error_span(&word, start, start + 22);
            Tcl_DStringAppend(&word, "...", 3);
        } else {
            append_error_span(&word, start, end);
        }
        Tcl_DStringAppend(&result, "invalid bareword \"", -1);
        Tcl_DStringAppend(&result, Tcl_DStringValue(&word), Tcl_DStringLength(&word));
        Tcl_DStringAppend(&result, "\"", 1);
    } else if (kind == XTL_EXPR_BADCHAR) {
        Tcl_DStringAppend(&result, "invalid character \"", -1);
        append_error_span(&result, start, end);
        Tcl_DStringAppend(&result, "\"", 1);
    } else {
        Tcl_DStringAppend(&result, message, -1);
    }
    if (mark) Tcl_DStringAppend(&result, " at _@_", -1);
    Tcl_DStringAppend(&result, "\nin expression \"", -1);
    const char *begin = p->string, *finish = p->end;
    if (start - begin > 24) {
        begin = start - 22;
        while (begin < start && ((unsigned char)*begin & 0xc0) == 0x80) ++begin;
        Tcl_DStringAppend(&result, "...", 3);
    }
    if (finish - end > 24) {
        finish = end + 22;
        while (finish > end && ((unsigned char)*finish & 0xc0) == 0x80) --finish;
    }
    append_error_span(&result, begin, start);
    if (mark) Tcl_DStringAppend(&result, "_@_", 3);
    if (bareword)
        Tcl_DStringAppend(&result, Tcl_DStringValue(&word), Tcl_DStringLength(&word));
    else
        append_error_span(&result, start, end);
    append_error_span(&result, end, finish);
    if (finish < p->end) Tcl_DStringAppend(&result, "...", 3);
    Tcl_DStringAppend(&result, "\"", 1);
    if (bareword) {
        const char *name = Tcl_DStringValue(&word);
        Tcl_DStringAppend(&result, ";\nshould be \"$", -1);
        Tcl_DStringAppend(&result, name, -1);
        Tcl_DStringAppend(&result, "\" or \"{", -1);
        Tcl_DStringAppend(&result, name, -1);
        Tcl_DStringAppend(&result, "}\" or \"", -1);
        Tcl_DStringAppend(&result, name, -1);
        Tcl_DStringAppend(&result, "(...)\" or ...", -1);
        if (radix) Tcl_DStringAppend(&result, kind == XTL_EXPR_BAD_BINARY ?
                                    " (invalid binary number?)" : " (invalid octal number?)", -1);
    }
    Tcl_SetObjResult(p->interp, Tcl_NewStringObj(Tcl_DStringValue(&result), Tcl_DStringLength(&result)));
    Tcl_DStringFree(&result);
    Tcl_DStringFree(&word);
}

int Tcl_ParseExpr(Tcl_Interp *ip, const char *s, Tcl_Size n, Tcl_Parse *p) {
    init(p, ip, s, n);
    p->numWords = 0;
    p->term = p->end;
    ExprTokens tokens = {.parse = p, .enclosing = -1};
    Xtl_ExprTokenSink sink = {.data = &tokens, .emit = emit_expr_token, .error = expr_parse_error};
    int rc = Xtl_ParseExprTokens(s, (size_t)(p->end - s), &sink, &p->term);
    if (rc != TCL_OK) {
        Tcl_FreeParse(p);
        p->incomplete = 0;
    } else {
        p->term = p->end;
    }
    return rc;
}

int Tcl_ParseCommand(Tcl_Interp *ip, const char *s, Tcl_Size n, int nested, Tcl_Parse *p) {
    init(p, ip, s, n);
    p->commentStart = NULL;
    p->commentSize = 0;
    p->commandSize = 0;
    p->numWords = 0;
    const char *q = s, *end = p->end;
    /* Leading newlines and comments are skipped; a semicolon is an empty
     * command terminator, not whitespace. */
    while (q < end) {
        const char *continuation = Xtl_LineContinuationEnd(q, end);
        if (space(*q) || *q == '\n') { q++; continue; }
        if (continuation) { q = continuation; continue; }
        if (*q != '#') break;
        if (!p->commentStart) p->commentStart = q;
        while (q < end && *q != '\n') {
            if (*q == '\\' && q + 1 < end) q++;
            q++;
        }
        if (q < end) q++;
        p->commentSize = q - p->commentStart;
    }
    p->commandStart = q;
    while (q < end && *q != ';' && *q != '\n' && !(nested && *q == ']')) {
        const char *word = q, *next;
        int expand = end - q > 3 && !memcmp(q, "{*}", 3) &&
                     !space(q[3]) && q[3] != '\n' && q[3] != ';' &&
                     !(nested && q[3] == ']') && !Xtl_LineContinuationEnd(q + 3, end);
        if (expand) q += 3;
        Tcl_Size wi = p->numTokens;
        if (add(p, TCL_TOKEN_WORD, word, word) != TCL_OK) return TCL_ERROR;
        int kind = *q;
        if (kind == '{') {
            if (braces(p, q, end, &next) != TCL_OK) return TCL_ERROR;
            q = next;
        } else if (kind == '"') {
            if (quoted(p, q, end, &next) != TCL_OK) return TCL_ERROR;
            q = next;
        } else {
            const char *start = q;
            while (q < end && !space(*q) && *q != '\n' && *q != ';' &&
                   !(nested && *q == ']')) {
                if (*q == '\\') {
                    if (Xtl_LineContinuationEnd(q, end)) break;
                    char b[4]; size_t len;
                    q = decode_backslash(q, end, b, &len);
                } else if (*q == '$') {
                    Xtl_VarSpan v;
                    const char *err = Xtl_ScanVariable(q, end, &v);
                    if (err) return fail_scan(p, err, q);
                    q = v.end;
                } else if (*q == '[') {
                    const char *nextBracket;
                    const char *err = Xtl_ScanBracket(q, end, &nextBracket, NULL);
                    if (err) return fail_scan(p, err, q);
                    q = nextBracket;
                } else q++;
            }
            if (parts(p, start, q) != TCL_OK) return TCL_ERROR;
        }
        p->tokenPtr[wi].size = q - word;
        p->tokenPtr[wi].numComponents = p->numTokens - wi - 1;
        if (expand) p->tokenPtr[wi].type = TCL_TOKEN_EXPAND_WORD;
        else if (p->tokenPtr[wi].numComponents == 1 &&
                 p->tokenPtr[wi + 1].type == TCL_TOKEN_TEXT)
            p->tokenPtr[wi].type = TCL_TOKEN_SIMPLE_WORD;
        p->numWords++;
        if (q < end && !space(*q) && *q != '\n' && *q != ';' &&
            !(nested && *q == ']') && !Xtl_LineContinuationEnd(q, end))
            return fail(p, kind == '{' ? "extra characters after close-brace" :
                        "extra characters after close-quote",
                        kind == '{' ? TCL_PARSE_BRACE_EXTRA : TCL_PARSE_QUOTE_EXTRA, q);
        while (q < end) {
            const char *cont = Xtl_LineContinuationEnd(q, end);
            if (space(*q)) q++;
            else if (cont) {
                if (q + 2 == end) p->incomplete = 1;
                q = cont;
            }
            else break;
        }
    }
    if (q < end) q++;
    p->commandSize = q - p->commandStart;
    p->term = q;
    return TCL_OK;
}

static int eval_tokens(Tcl_Interp *ip, Tcl_Token *tokens, Tcl_Size count, int depth);

static int eval_variable(Tcl_Interp *ip, Tcl_Token *token, int depth, Tcl_Obj **value) {
    Tcl_Token *name = token + 1;
    if (name->type != TCL_TOKEN_TEXT || name->size < 0 || name->size > INT_MAX)
        return Xtl_SetError(ip, "invalid variable name token");

    Tcl_Obj *index = NULL;
    if (token->numComponents > 1) {
        int code = eval_tokens(ip, token + 2, token->numComponents - 1, depth + 1);
        if (code != TCL_OK) return code;
        index = Tcl_GetObjResult(ip);
        Tcl_IncrRefCount(index);
    }

    Tcl_Obj *nameObj = Xtl_NewStringObj(name->start, (int)name->size);
    int code = TCL_OK;
    if (!nameObj) {
        code = Xtl_SetError(ip, "out of memory");
    } else {
        *value = Tcl_ObjGetVar2(ip, nameObj, index, TCL_LEAVE_ERR_MSG);
        if (!*value) code = TCL_ERROR;
    }
    Xtl_DecrRefCount(nameObj);
    Xtl_DecrRefCount(index);
    return code;
}

static int eval_tokens(Tcl_Interp *ip, Tcl_Token *tokens, Tcl_Size count, int depth) {
    if (depth >= ip->recursionLimit)
        return Xtl_SetError(ip, "too many nested substitutions");

    Tcl_DString text;
    Tcl_DStringInit(&text);
    Tcl_Obj *firstValue = NULL;
    int havePart = 0;
    int code = TCL_OK;
    for (Tcl_Size i = 0; i < count && code == TCL_OK; i++) {
        Tcl_Token *token = tokens + i;
        Tcl_Obj *value = NULL;
        const char *bytes = token->start;
        Tcl_Size length = token->size;
        char backslash[4];
        size_t decoded;
        if (length < 0 || length > INT_MAX) {
            code = Xtl_SetError(ip, "invalid token size");
            break;
        }
        switch (token->type) {
        case TCL_TOKEN_TEXT:
            break;
        case TCL_TOKEN_BS:
            if (length == 0) {
                code = Xtl_SetError(ip, "empty backslash token");
                break;
            }
            decode_backslash(bytes, bytes + length, backslash, &decoded);
            bytes = backslash;
            length = (Tcl_Size)decoded;
            break;
        case TCL_TOKEN_COMMAND:
            if (length < 2) {
                code = Xtl_SetError(ip, "invalid command token");
                break;
            }
            /* Evaluate as a nested script, preserving nonstandard completion
             * codes even when the caller entered through the C API. */
            code = Xtl_EvalText(ip, bytes + 1, (size_t)length - 2, 1);
            value = Tcl_GetObjResult(ip);
            break;
        case TCL_TOKEN_VARIABLE:
            if (token->numComponents < 1 || token->numComponents >= count - i) {
                code = Xtl_SetError(ip, "invalid variable token components");
                break;
            }
            code = eval_variable(ip, token, depth, &value);
            i += token->numComponents;
            if (code != TCL_OK) value = Tcl_GetObjResult(ip);
            break;
        default:
            code = Xtl_SetError(ip, "unexpected token type %d", token->type);
            break;
        }
        if (code == TCL_ERROR || code == TCL_BREAK || code == TCL_CONTINUE) break;

        /* A sole substitution keeps its object representation. Retain it
         * across subsequent evaluations, which may change the result or
         * replace the variable that originally owned the value. */
        if (!havePart && value) {
            Tcl_IncrRefCount(value);
            firstValue = value;
        } else {
            Tcl_Size firstLength = 0;
            const char *firstBytes = firstValue ? Tcl_GetStringFromObj(firstValue, &firstLength) : NULL;
            if (value) bytes = Tcl_GetStringFromObj(value, &length);
            if (length > INT_MAX - firstLength - Tcl_DStringLength(&text)) {
                code = Xtl_SetError(ip, "word too large");
                break;
            }
            if (firstValue) Tcl_DStringAppend(&text, firstBytes, firstLength);
            Tcl_DStringAppend(&text, bytes, length);
            Xtl_DecrRefCount(firstValue);
            firstValue = NULL;
        }
        havePart = 1;
    }
    if (code != TCL_ERROR) {
        if (firstValue) {
            Tcl_SetObjResult(ip, firstValue);
        } else if (havePart) {
            Tcl_Obj *result = Xtl_NewStringObj(Tcl_DStringValue(&text), (int)Tcl_DStringLength(&text));
            if (result) {
                Tcl_SetObjResult(ip, result);
                Tcl_DecrRefCount(result);
            } else {
                code = Xtl_SetError(ip, "out of memory");
            }
        } else {
            Tcl_ResetResult(ip);
        }
    }
    Xtl_DecrRefCount(firstValue);
    Tcl_DStringFree(&text);
    return code;
}

int Tcl_EvalTokensStandard(Tcl_Interp *interp, Tcl_Token *tokenPtr, Tcl_Size numTokens) {
    if (!interp) return TCL_ERROR;
    if (numTokens < 0 || (numTokens != 0 && !tokenPtr))
        return Xtl_SetError(interp, "invalid token array");
    Tcl_Preserve(interp);
    Tcl_Obj *previous = Tcl_GetObjResult(interp);
    Tcl_IncrRefCount(previous);
    int code = eval_tokens(interp, tokenPtr, numTokens, 0);
    Tcl_DecrRefCount(previous);
    Tcl_Release(interp);
    return code;
}

const char *Tcl_ParseVar(Tcl_Interp *interp, const char *start, const char **termPtr) {
    if (!interp) return NULL;
    Tcl_Parse parse;
    if (Tcl_ParseVarName(interp, start, TCL_AUTO_LENGTH, &parse, 0) != TCL_OK)
        return NULL;
    if (termPtr) *termPtr = start + parse.tokenPtr->size;
    if (parse.tokenPtr->type == TCL_TOKEN_TEXT) {
        Tcl_FreeParse(&parse);
        return "$";
    }
    Tcl_Preserve(interp);
    const char *value = NULL;
    if (Tcl_EvalTokensStandard(interp, parse.tokenPtr, parse.numTokens) == TCL_OK &&
        !interp->deleted) {
        /* This result object also belongs to the variable. */
        value = Tcl_GetStringResult(interp);
        Tcl_ResetResult(interp);
    }
    Tcl_FreeParse(&parse);
    Tcl_Release(interp);
    return value;
}
