#ifndef XTL_TCL_PARSE_H
#define XTL_TCL_PARSE_H

/* Included by tcl.h after Tcl_Size and Tcl_Interp have been declared. */
typedef struct Tcl_Token {
    int type;
    const char *start;
    Tcl_Size size;
    Tcl_Size numComponents;
} Tcl_Token;

#define TCL_TOKEN_WORD 1
#define TCL_TOKEN_SIMPLE_WORD 2
#define TCL_TOKEN_TEXT 4
#define TCL_TOKEN_BS 8
#define TCL_TOKEN_COMMAND 16
#define TCL_TOKEN_VARIABLE 32
#define TCL_TOKEN_SUB_EXPR 64
#define TCL_TOKEN_OPERATOR 128
#define TCL_TOKEN_EXPAND_WORD 256

#define TCL_PARSE_SUCCESS 0
#define TCL_PARSE_QUOTE_EXTRA 1
#define TCL_PARSE_BRACE_EXTRA 2
#define TCL_PARSE_MISSING_BRACE 3
#define TCL_PARSE_MISSING_BRACKET 4
#define TCL_PARSE_MISSING_PAREN 5
#define TCL_PARSE_MISSING_QUOTE 6
#define TCL_PARSE_MISSING_VAR_BRACE 7
#define TCL_PARSE_SYNTAX 8
#define TCL_PARSE_BAD_NUMBER 9
#ifndef NUM_STATIC_TOKENS
#define NUM_STATIC_TOKENS 20
#endif

typedef struct Tcl_Parse {
    const char *commentStart;
    Tcl_Size commentSize;
    const char *commandStart;
    Tcl_Size commandSize, numWords;
    Tcl_Token *tokenPtr;
    Tcl_Size numTokens, tokensAvailable;
    int errorType, incomplete;
    const char *string, *end;
    Tcl_Interp *interp;
    const char *term;
    Tcl_Token staticTokens[NUM_STATIC_TOKENS];
} Tcl_Parse;

int Tcl_ParseCommand(Tcl_Interp *, const char *, Tcl_Size, int, Tcl_Parse *);
int Tcl_ParseExpr(Tcl_Interp *, const char *, Tcl_Size, Tcl_Parse *);
int Tcl_ParseBraces(Tcl_Interp *, const char *, Tcl_Size, Tcl_Parse *, int, const char **);
int Tcl_ParseQuotedString(Tcl_Interp *, const char *, Tcl_Size, Tcl_Parse *, int, const char **);
int Tcl_ParseVarName(Tcl_Interp *, const char *, Tcl_Size, Tcl_Parse *, int);
const char *Tcl_ParseVar(Tcl_Interp *interp, const char *start, const char **termPtr);
int Tcl_EvalTokensStandard(Tcl_Interp *interp, Tcl_Token *tokenPtr, Tcl_Size numTokens);
void Tcl_FreeParse(Tcl_Parse *);

#endif
