#include "tcl.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; \
} } while (0)

static int TestTokenEvaluation(void) {
    Tcl_Interp *ip = Tcl_CreateInterp();
    CHECK(ip != NULL);
    CHECK(Tcl_Eval(ip, "set x VALUE; set k key; set a(key) element; set order {}") == TCL_OK);

    Tcl_Parse p;
    const char quoted[] = "\"${x}:$a($k):[lappend order first]:[lappend order second]\\n\"";
    CHECK(Tcl_ParseQuotedString(ip, quoted, -1, &p, 0, NULL) == TCL_OK);
    CHECK(Tcl_EvalTokensStandard(ip, p.tokenPtr, p.numTokens) == TCL_OK);
    CHECK(strcmp(Tcl_GetStringResult(ip), "VALUE:element:first:first second\n") == 0);
    Tcl_FreeParse(&p);

    const char command[] = "set x $a($k)";
    CHECK(Tcl_ParseCommand(ip, command, -1, 0, &p) == TCL_OK);
    Tcl_Token *word = p.tokenPtr + 4;
    CHECK(Tcl_EvalTokensStandard(ip, word + 1, word->numComponents) == TCL_OK);
    Tcl_Obj *element = Tcl_GetVar2Ex(ip, "a", "key", 0);
    CHECK(Tcl_GetObjResult(ip) == element);
    Tcl_FreeParse(&p);

    CHECK(Tcl_Eval(ip, "set x before; set y after; "
                       "proc onread {args} {set ::x replaced}; trace add variable y read onread") == TCL_OK);
    CHECK(Tcl_ParseQuotedString(ip, "\"$x$y$x\"", -1, &p, 0, NULL) == TCL_OK);
    CHECK(Tcl_EvalTokensStandard(ip, p.tokenPtr, p.numTokens) == TCL_OK);
    CHECK(strcmp(Tcl_GetStringResult(ip), "beforeafterreplaced") == 0);
    Tcl_FreeParse(&p);

    const char withNul[] = {'{', 'A', '\0', 'B', '}'};
    CHECK(Tcl_ParseBraces(ip, withNul, sizeof(withNul), &p, 0, NULL) == TCL_OK);
    CHECK(Tcl_EvalTokensStandard(ip, p.tokenPtr, p.numTokens) == TCL_OK);
    Tcl_Size length;
    const char *bytes = Tcl_GetStringFromObj(Tcl_GetObjResult(ip), &length);
    CHECK(length == 3 && memcmp(bytes, withNul + 1, 3) == 0);
    Tcl_FreeParse(&p);

    const struct { const char *quoted; int code; const char *result; } completions[] = {
        {"\"pre[break][error unreachable]\"", TCL_BREAK, "pre"},
        {"\"pre[continue][error unreachable]\"", TCL_CONTINUE, "pre"},
        {"\"pre[return yes][error unreachable]\"", TCL_RETURN, "preyes"},
        {"\"pre[return -level 0 -code 17 yes][error unreachable]\"", 17, "preyes"},
        {"\"pre$a([return yes])[error unreachable]\"", TCL_RETURN, "preyes"},
        {"\"pre[error failure][error unreachable]\"", TCL_ERROR, "failure"},
    };
    for (size_t i = 0; i < sizeof(completions) / sizeof(*completions); ++i) {
        CHECK(Tcl_ParseQuotedString(ip, completions[i].quoted, -1, &p, 0, NULL) == TCL_OK);
        CHECK(Tcl_EvalTokensStandard(ip, p.tokenPtr, p.numTokens) == completions[i].code);
        CHECK(strcmp(Tcl_GetStringResult(ip), completions[i].result) == 0);
        Tcl_FreeParse(&p);
    }

    const char indirect[] = "$a([set k])suffix";
    const char *term = NULL;
    const char *value = Tcl_ParseVar(ip, indirect, &term);
    CHECK(term == strstr(indirect, "suffix") && value && strcmp(value, "element") == 0);
    CHECK(strcmp(Tcl_GetStringResult(ip), "") == 0);
    CHECK(Tcl_Eval(ip, "set marker unchanged") == TCL_OK);
    CHECK(strcmp(value, "element") == 0);

    const char dollar[] = "$-";
    value = Tcl_ParseVar(ip, dollar, &term);
    CHECK(term == dollar + 1 && value && strcmp(value, "$") == 0);
    CHECK(strcmp(Tcl_GetStringResult(ip), "unchanged") == 0);
    const char invalid[] = "$a(";
    CHECK(Tcl_ParseVar(ip, invalid, &term) == NULL && term == dollar + 1);
    CHECK(strstr(Tcl_GetStringResult(ip), "missing )") != NULL);
    const char missing[] = "$missing!";
    CHECK(Tcl_ParseVar(ip, missing, &term) == NULL && term == missing + 8);
    CHECK(strstr(Tcl_GetStringResult(ip), "no such variable") != NULL);
    Tcl_DeleteInterp(ip);
    return 0;
}

static int TestParseExpr(void) {
    const char expr[] = " ((2 + 3)) ** -sum($a($key), \"x[cmd]\") ? {t} : rand()  ";
    const struct { int type, offset, size, components; } expected[] = {
        {TCL_TOKEN_SUB_EXPR, 1, 52, 26}, {TCL_TOKEN_OPERATOR, 39, 1, 0},
        {TCL_TOKEN_SUB_EXPR, 1, 37, 20}, {TCL_TOKEN_OPERATOR, 11, 2, 0},
        {TCL_TOKEN_SUB_EXPR, 3, 5, 5}, {TCL_TOKEN_OPERATOR, 5, 1, 0},
        {TCL_TOKEN_SUB_EXPR, 3, 1, 1}, {TCL_TOKEN_TEXT, 3, 1, 0},
        {TCL_TOKEN_SUB_EXPR, 7, 1, 1}, {TCL_TOKEN_TEXT, 7, 1, 0},
        {TCL_TOKEN_SUB_EXPR, 14, 24, 12}, {TCL_TOKEN_OPERATOR, 14, 1, 0},
        {TCL_TOKEN_SUB_EXPR, 15, 23, 10}, {TCL_TOKEN_OPERATOR, 15, 3, 0},
        {TCL_TOKEN_SUB_EXPR, 19, 8, 4}, {TCL_TOKEN_VARIABLE, 19, 8, 3},
        {TCL_TOKEN_TEXT, 20, 1, 0}, {TCL_TOKEN_VARIABLE, 22, 4, 1},
        {TCL_TOKEN_TEXT, 23, 3, 0}, {TCL_TOKEN_SUB_EXPR, 29, 8, 3},
        {TCL_TOKEN_WORD, 29, 8, 2}, {TCL_TOKEN_TEXT, 30, 1, 0},
        {TCL_TOKEN_COMMAND, 31, 5, 0}, {TCL_TOKEN_SUB_EXPR, 41, 3, 1},
        {TCL_TOKEN_TEXT, 42, 1, 0}, {TCL_TOKEN_SUB_EXPR, 47, 6, 1},
        {TCL_TOKEN_OPERATOR, 47, 4, 0},
    };
    Tcl_Interp *ip = Tcl_CreateInterp();
    CHECK(ip != NULL);
    Tcl_SetObjResult(ip, Tcl_NewStringObj("retained", -1));
    Tcl_Obj *result = Tcl_GetObjResult(ip);
    Tcl_Parse p;
    p.commentStart = p.commandStart = expr;
    p.commentSize = p.commandSize = p.numWords = 99;
    CHECK(Tcl_ParseExpr(ip, expr, -1, &p) == TCL_OK);
    CHECK(Tcl_GetObjResult(ip) == result);
    CHECK(p.commentStart == expr && p.commandStart == expr);
    CHECK(p.commentSize == 99 && p.commandSize == 99 && p.numWords == 0);
    CHECK(p.string == expr && p.term == expr + sizeof(expr) - 1 && p.term == p.end);
    CHECK(p.errorType == TCL_PARSE_SUCCESS && !p.incomplete);
    CHECK(p.numTokens == sizeof(expected) / sizeof(*expected) && p.tokenPtr != p.staticTokens);
    for (Tcl_Size i = 0; i < p.numTokens; ++i) {
        Tcl_Token token = p.tokenPtr[i];
        CHECK(token.type == expected[i].type && token.start == expr + expected[i].offset);
        CHECK(token.size == expected[i].size && token.numComponents == expected[i].components);
    }
    Tcl_FreeParse(&p);

    const char counted[] = {'"', 'a', '\0', 'b', '"', '+', '1', 'x'};
    CHECK(Tcl_ParseExpr(NULL, counted, 7, &p) == TCL_OK);
    CHECK(p.end == counted + 7 && p.tokenPtr == p.staticTokens && p.numTokens == 9);
    CHECK(p.tokenPtr[3].type == TCL_TOKEN_WORD && p.tokenPtr[3].numComponents == 3);
    CHECK(p.tokenPtr[5].type == TCL_TOKEN_TEXT && p.tokenPtr[5].start == counted + 2);
    CHECK(p.tokenPtr[5].size == 1);
    Tcl_FreeParse(&p);

    const char comment[] = "1 #note\n+2";
    CHECK(Tcl_ParseExpr(NULL, comment, -1, &p) == TCL_OK);
    CHECK(p.tokenPtr[0].size == 9 && p.tokenPtr[1].start == comment + 2);
    CHECK(p.tokenPtr[1].type == TCL_TOKEN_OPERATOR && p.tokenPtr[1].size == 5);
    Tcl_FreeParse(&p);

    const struct {
        const char *expr, *result, *errorCode;
        int type, offset;
    } errors[] = {
        {"", "empty expression\nin expression \"\"", "TCL PARSE EXPR EMPTY", TCL_PARSE_SYNTAX, 0},
        {"1 +", "missing operand at _@_\nin expression \"1 +_@_\"", "TCL PARSE EXPR MISSING",
         TCL_PARSE_SYNTAX, 3},
        {"(1", "unbalanced open paren\nin expression \"(1\"", "TCL PARSE EXPR UNBALANCED",
         TCL_PARSE_MISSING_PAREN, 2},
        {"$x + [list $a(", "missing )\nin expression \"$x + [list $a(\"", "TCL PARSE EXPR UNBALANCED",
         TCL_PARSE_MISSING_PAREN, 13},
        {"0b102", "invalid bareword \"0b102\"\nin expression \"0b102\";\n"
         "should be \"$0b102\" or \"{0b102}\" or \"0b102(...)\" or ... (invalid binary number?)",
         "TCL PARSE EXPR BADNUMBER BINARY", TCL_PARSE_BAD_NUMBER, 5},
    };
    Tcl_Obj *key = Tcl_NewStringObj("-errorcode", -1);
    Tcl_IncrRefCount(key);
    for (size_t i = 0; i < sizeof(errors) / sizeof(*errors); ++i) {
        CHECK(Tcl_ParseExpr(ip, errors[i].expr, -1, &p) == TCL_ERROR);
        CHECK(p.errorType == errors[i].type && !p.incomplete);
        CHECK(p.term == errors[i].expr + errors[i].offset);
        CHECK(!strcmp(Tcl_GetStringResult(ip), errors[i].result));
        Tcl_Obj *options = Tcl_GetReturnOptions(ip, TCL_ERROR), *errorCode = NULL;
        Tcl_IncrRefCount(options);
        CHECK(Tcl_DictObjGet(ip, options, key, &errorCode) == TCL_OK && errorCode != NULL);
        CHECK(!strcmp(Tcl_GetString(errorCode), errors[i].errorCode));
        Tcl_DecrRefCount(options);
    }
    Tcl_DecrRefCount(key);
    CHECK(Tcl_ParseExpr(NULL, "1+2+3+4+5+6+7+8+9+10+", -1, &p) == TCL_ERROR);
    CHECK(Tcl_ParseExpr(NULL, "1/0", -1, &p) == TCL_OK); /* Parsing never evaluates. */
    CHECK(p.numTokens == 6);
    Tcl_FreeParse(&p);
    Tcl_DeleteInterp(ip);
    return 0;
}

int main(void) {
    Tcl_Parse p;
    const char s[] = "# hi\n list {*}$x {a\\\n b};next";
    CHECK(Tcl_ParseCommand(NULL, s, -1, 0, &p) == TCL_OK);
    CHECK(p.commentStart == s && p.commentSize == 5);
    CHECK(p.commandStart == s + 6 && p.commandSize == 19);
    CHECK(p.numWords == 3 && p.numTokens == 9);
    CHECK(p.tokenPtr[2].type == TCL_TOKEN_EXPAND_WORD);
    CHECK(p.tokenPtr[3].type == TCL_TOKEN_VARIABLE);
    CHECK(p.tokenPtr[3].start == s + 14 && p.tokenPtr[3].size == 2);
    CHECK(p.tokenPtr[7].type == TCL_TOKEN_BS);
    Tcl_FreeParse(&p);

    const char binary[] = {'a', 0, 'b', ';', 'x'};
    CHECK(Tcl_ParseCommand(NULL, binary, 5, 0, &p) == TCL_OK);
    CHECK(p.commandSize == 4 && p.numTokens == 4);
    CHECK(p.tokenPtr[0].type == TCL_TOKEN_WORD && p.tokenPtr[0].size == 3);
    CHECK(p.tokenPtr[2].type == TCL_TOKEN_TEXT && p.tokenPtr[2].start == binary + 1);
    CHECK(p.tokenPtr[2].size == 1);
    Tcl_FreeParse(&p);

    const char *term = NULL;
    const char quoted[] = "\"hi $x [list a]\"tail";
    CHECK(Tcl_ParseQuotedString(NULL, quoted, -1, &p, 0, &term) == TCL_OK);
    CHECK(term == quoted + strlen(quoted) - 4);
    CHECK(p.numTokens == 5 && p.tokenPtr[1].type == TCL_TOKEN_VARIABLE);
    CHECK(p.tokenPtr[4].type == TCL_TOKEN_COMMAND);
    Tcl_FreeParse(&p);

    const char array[] = "$a($b)";
    CHECK(Tcl_ParseVarName(NULL, array, -1, &p, 0) == TCL_OK);
    CHECK(p.numTokens == 4 && p.tokenPtr[0].numComponents == 3);
    CHECK(p.tokenPtr[2].type == TCL_TOKEN_VARIABLE);
    Tcl_FreeParse(&p);

    const char escapes[] = "list a$! \\\xc3\xa9 \\";
    CHECK(Tcl_ParseCommand(NULL, escapes, -1, 0, &p) == TCL_OK);
    CHECK(p.numWords == 4 && p.numTokens == 10);
    CHECK(p.tokenPtr[4].type == TCL_TOKEN_TEXT && p.tokenPtr[4].size == 1);
    CHECK(p.tokenPtr[7].type == TCL_TOKEN_BS && p.tokenPtr[7].size == 3);
    CHECK(p.tokenPtr[8].type == TCL_TOKEN_SIMPLE_WORD);
    Tcl_FreeParse(&p);

    const char first[] = "{first}", second[] = "{second}";
    CHECK(Tcl_ParseBraces(NULL, first, -1, &p, 0, &term) == TCL_OK);
    CHECK(Tcl_ParseBraces(NULL, second, -1, &p, 1, &term) == TCL_OK);
    CHECK(p.numTokens == 2 && p.tokenPtr[0].start == first + 1);
    CHECK(p.tokenPtr[1].start == second + 1 && term == second + 8);
    Tcl_FreeParse(&p);

    const char many[] = "a a a a a a a a a a a a a a a";
    CHECK(Tcl_ParseCommand(NULL, many, -1, 0, &p) == TCL_OK);
    CHECK(p.numWords == 15 && p.numTokens == 30 && p.tokenPtr != p.staticTokens);
    Tcl_FreeParse(&p);

    CHECK(Tcl_ParseBraces(NULL, "{", 1, &p, 0, NULL) == TCL_ERROR);
    CHECK(p.errorType == TCL_PARSE_MISSING_BRACE && p.incomplete);
    CHECK(Tcl_ParseQuotedString(NULL, "\"$a(", -1, &p, 0, &term) == TCL_ERROR);
    CHECK(p.errorType == TCL_PARSE_MISSING_PAREN && p.incomplete);
    CHECK(Tcl_ParseCommand(NULL, "list [list {", -1, 0, &p) == TCL_ERROR);
    CHECK(p.errorType == TCL_PARSE_MISSING_BRACE && p.incomplete);
    CHECK(Tcl_ParseCommand(NULL, "list [list {a}junk]", -1, 0, &p) == TCL_ERROR);
    CHECK(p.errorType == TCL_PARSE_BRACE_EXTRA && !p.incomplete);
    CHECK(!Tcl_CommandComplete("list {"));
    CHECK(Tcl_CommandComplete("list {a}junk"));
    return TestTokenEvaluation() || TestParseExpr();
}
