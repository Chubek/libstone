#pragma once
/* Frontend syntax structures: the public definitions live in <xtl.h>
 * (read-only introspection); this header only declares the parser entry
 * points used inside Xtl. */
#include "xtl.h"

void Xtl_ScriptInit(Xtl_Script *s);
void Xtl_ScriptFree(Xtl_Script *s);
int Xtl_ParseScript(const char *src, size_t len, Xtl_Script *out,
                       char **errMsg);

typedef struct {
    const char *next;
    const char *end;
    Xtl_Loc loc;
    const char *commandStart;
    const char *commandEnd;
    const char *errorAt;
    const char *error;
    int incomplete;
} Xtl_ParseCursor;

typedef struct {
    const char *name;
    size_t nameLen;
    const char *index;
    size_t indexLen;
    const char *end;
} Xtl_VarSpan;

/* Returns 1 for a command, 0 at end of input, or -1 on syntax error. */
int Xtl_ParseNext(Xtl_ParseCursor *cursor, Xtl_Command *cmd);
void Xtl_CommandFree(Xtl_Command *cmd);
int Xtl_ScriptComplete(const char *src, size_t len);

/* Scanner entry points shared by the parser and word substitution.
 * The passed string starts with '$' or '[' respectively. */
const char *Xtl_ScanVariable(const char *start, const char *end, Xtl_VarSpan *span);
const char *Xtl_ScanBracket(const char *start, const char *end, const char **after,
                            const char **completePrefix);
const char *Xtl_ScanExprWord(const char *start, const char *end, const char **after,
                            const char **errorAt);
const char *Xtl_LineContinuationEnd(const char *start, const char *end);
/* Decode an escape into up to four bytes; return the first unconsumed byte. */
const char *Xtl_DecodeBackslash(const char *start, const char *end,
                               char bytes[4], size_t *len);
