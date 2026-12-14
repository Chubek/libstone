#include "syntax.h"
#include "liblr_bridge.h"
#include "xtlmt_heap.h"
#include <string.h>

enum { MAX_PARSE_NESTING = 256 };
typedef enum { BARE_TEXT, QUOTED_TEXT, ARRAY_INDEX } TextContext;

void Xtl_ScriptInit(Xtl_Script *s) { memset(s, 0, sizeof(*s)); }

static void FreeWord(Xtl_Word *word) {
    for (size_t i = 0; i < word->nsegs; i++) dt_free(word->segs[i].text);
    dt_free(word->segs);
}

void Xtl_CommandFree(Xtl_Command *cmd) {
    for (size_t i = 0; i < cmd->nwords; i++) FreeWord(&cmd->words[i]);
    dt_free(cmd->words);
    memset(cmd, 0, sizeof(*cmd));
}

void Xtl_ScriptFree(Xtl_Script *s) {
    for (size_t i = 0; i < s->ncmds; i++) Xtl_CommandFree(&s->cmds[i]);
    dt_free(s->cmds);
    Xtl_ScriptInit(s);
}

static int AddWord(Xtl_Command *cmd, Xtl_Word word) {
    if (cmd->nwords == cmd->cap) {
        size_t cap = cmd->cap ? cmd->cap * 2 : 4;
        Xtl_Word *words = dt_realloc(cmd->words, sizeof(*words) * cap);
        if (!words) return -1;
        cmd->words = words;
        cmd->cap = cap;
    }
    cmd->words[cmd->nwords++] = word;
    return 0;
}

static int AddSegment(Xtl_Word *word, Xtl_WordKind kind, const char *start,
                      const char *end, Xtl_Loc loc) {
    if (!word->segs) {
        word->cap = word->isExpand ? 2 : 1;
        word->segs = dt_malloc(sizeof(*word->segs) * word->cap);
        if (!word->segs) return -1;
    }
    size_t len = (size_t)(end - start);
    char *text = dt_malloc(len + 1);
    if (!text) return -1;
    memcpy(text, start, len);
    text[len] = '\0';
    word->segs[word->nsegs++] = (Xtl_WordSeg){kind, text, len, loc};
    return 0;
}

static int IsSpace(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\v' || ch == '\f' || ch == '\r';
}

static int IsCommandEnd(char ch, int nested) {
    return ch == '\n' || ch == ';' || (nested && ch == ']');
}

const char *Xtl_LineContinuationEnd(const char *start, const char *end) {
    if (end - start < 2 || start[0] != '\\' || start[1] != '\n') return NULL;
    const char *p = start + 2;
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    return p;
}

static int HexDigit(char ch) {
    if ('0' <= ch && ch <= '9') return ch - '0';
    if ('a' <= ch && ch <= 'f') return ch - 'a' + 10;
    if ('A' <= ch && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static size_t EncodeUtf8(unsigned value, char bytes[4]) {
    if (value > 0x10ffff) value = 0xfffd;
    /* Tcl strings encode U+0000 as two bytes, leaving raw NUL for C strings. */
    if (value && value < 0x80) {
        bytes[0] = (char)value;
        return 1;
    }
    if (value < 0x800) {
        bytes[0] = (char)(0xc0 | (value >> 6));
        bytes[1] = (char)(0x80 | (value & 0x3f));
        return 2;
    }
    if (value < 0x10000) {
        bytes[0] = (char)(0xe0 | (value >> 12));
        bytes[1] = (char)(0x80 | ((value >> 6) & 0x3f));
        bytes[2] = (char)(0x80 | (value & 0x3f));
        return 3;
    }
    bytes[0] = (char)(0xf0 | (value >> 18));
    bytes[1] = (char)(0x80 | ((value >> 12) & 0x3f));
    bytes[2] = (char)(0x80 | ((value >> 6) & 0x3f));
    bytes[3] = (char)(0x80 | (value & 0x3f));
    return 4;
}

const char *Xtl_DecodeBackslash(const char *start, const char *end,
                               char bytes[4], size_t *len) {
    const char *p = start + 1;
    *len = 1;
    if (p == end || *p == '\0') {
        bytes[0] = '\\';
        return p;
    }
    const char *continued = Xtl_LineContinuationEnd(start, end);
    if (continued) {
        bytes[0] = ' ';
        return continued;
    }
    char ch = *p++;
    switch (ch) {
        case 'a': bytes[0] = '\a'; return p;
        case 'b': bytes[0] = '\b'; return p;
        case 'f': bytes[0] = '\f'; return p;
        case 'n': bytes[0] = '\n'; return p;
        case 'r': bytes[0] = '\r'; return p;
        case 't': bytes[0] = '\t'; return p;
        case 'v': bytes[0] = '\v'; return p;
    }
    unsigned value = 0;
    if (ch == 'x' || ch == 'u' || ch == 'U') {
        const char *digits = p;
        int maxDigits = ch == 'x' ? 2 : ch == 'u' ? 4 : 8;
        while (p < end && p - digits < maxDigits && value <= 0x10fff) {
            int digit = HexDigit(*p);
            if (digit < 0) break;
            value = value * 16 + (unsigned)digit;
            p++;
        }
        if (p == digits) value = (unsigned char)ch;
    } else if (ch >= '0' && ch <= '7') {
        value = (unsigned)(ch - '0');
        while (p < end && p - start <= 3 && value < 32 && *p >= '0' && *p <= '7') {
            value = value * 8 + (unsigned)(*p++ - '0');
        }
    } else {
        /* Discard the backslash and leave the following UTF-8 bytes intact. */
        bytes[0] = ch;
        return p;
    }
    *len = EncodeUtf8(value, bytes);
    return p;
}

static const char *SkipSpaces(const char *p, const char *end, int *incomplete) {
    while (p < end) {
        if (IsSpace(*p)) {
            p++;
        } else {
            const char *next = Xtl_LineContinuationEnd(p, end);
            if (!next) break;
            if (end - p == 2) *incomplete = 1;
            p = next;
        }
    }
    return p;
}

static const char *SkipComment(const char *p, const char *end, int *incomplete) {
    p++; /* Skip the opening '#'. */
    while (p < end && *p != '\n') {
        /* A backslash escapes the following character, including a newline. */
        if (*p == '\\') {
            p++;
            if (p == end) break;
        }
        *incomplete = *p++ == '\n';
    }
    return p;
}

static void Advance(Xtl_ParseCursor *cursor, const char *next) {
    while (cursor->next < next) {
        if (*cursor->next++ == '\n') {
            cursor->loc.line++;
            cursor->loc.column = 1;
        } else {
            cursor->loc.column++;
        }
    }
}

/* Find a matching brace without treating any Tcl substitutions as syntax. */
static const char *ScanBraced(const char *p, const char *end, const char **close,
                              const char *missing) {
    size_t offset;
    int status = Xtl_LrCloseBrace(p, (size_t)(end - p), &offset);
    if (status < 0) return "out of memory";
    if (!status) return missing;
    *close = p + offset;
    return NULL;
}

static const char *ScanBracket(const char *start, const char *end,
                               const char **after, const char **completePrefix,
                                int depth, int *incomplete, const char **errorAt);
static const char *ScanVariable(const char *start, const char *end,
                                 Xtl_VarSpan *span, int depth, int *incomplete,
                                 const char **errorAt);

static const char *ScanText(const char *p, const char *end, const char **after,
                            TextContext context, int nested, int depth, int *incomplete,
                            const char **errorAt) {
    while (p < end) {
        char ch = *p;
        if ((context == BARE_TEXT && (IsSpace(ch) || IsCommandEnd(ch, nested))) ||
            (context == QUOTED_TEXT && ch == '"') ||
            (context == ARRAY_INDEX && (ch == ')' || ch == '(' ||
                                        ch == '"' || ch == '{' || ch == '}'))) break;
        if (ch == '\\') {
            const char *continued = Xtl_LineContinuationEnd(p, end);
            if (continued) {
                if (context == BARE_TEXT) break;
                p = continued;
            } else {
                p += (end - p > 1 && p[1] != '\0') ? 2 : 1;
            }
        } else if (ch == '[') {
            const char *err = ScanBracket(p, end, &p, NULL, depth + 1, incomplete, errorAt);
            if (err) return err;
        } else if (ch == '$') {
            Xtl_VarSpan var;
            const char *err = ScanVariable(p, end, &var, depth + 1, incomplete, errorAt);
            if (err) return err;
            p = var.end;
        } else {
            p++;
        }
    }
    *after = p;
    return NULL;
}

static const char *ScanVariable(const char *start, const char *end,
                                 Xtl_VarSpan *span, int depth, int *incomplete,
                                 const char **errorAt) {
    if (errorAt) *errorAt = start;
    if (depth > MAX_PARSE_NESTING) return "too many nested substitutions";
    const char *p = start + 1;
    *span = (Xtl_VarSpan){0};
    if (p < end && *p == '{') {
        if (errorAt) *errorAt = p;
        span->name = ++p;
        const char *err = ScanBraced(p, end, &p, "missing close-brace for variable name");
        if (err) return err;
        span->nameLen = (size_t)(p - span->name);
        span->end = p + 1;
        return NULL;
    }

    span->name = p;
    if (Xtl_LrVariableName(p, (size_t)(end - p), &span->nameLen) < 0) return "out of memory";
    p += span->nameLen;
    if (p < end && *p == '(') {
        const char *open = p;
        span->index = ++p;
        const char *err = ScanText(p, end, &p, ARRAY_INDEX, 0, depth, incomplete, errorAt);
        if (err) return err;
        if (errorAt) *errorAt = open;
        if (p == end) return "missing )";
        if (*p != ')') return "invalid character in array index";
        span->indexLen = (size_t)(p++ - span->index);
    }
    if (!span->nameLen && !span->index) span->name = NULL;
    span->end = p;
    return NULL;
}

static const char *ScanCommand(Xtl_ParseCursor *cursor, Xtl_Command *cmd,
                               int nested, int depth) {
    const char *p = cursor->next;
    const char *end = cursor->end;
    cursor->incomplete = 0;
    for (;;) {
        p = SkipSpaces(p, end, &cursor->incomplete);
        if (p == end) break;
        if (*p == '#') {
            p = SkipComment(p, end, &cursor->incomplete);
        } else if (*p == '\n' || *p == ';') {
            if (*p == ';') cursor->incomplete = 0;
            p++;
        } else {
            break;
        }
    }
    cursor->commandStart = cursor->commandEnd = p;
    if (cmd) {
        Advance(cursor, p);
        cmd->loc = cursor->loc;
    }
    while (p < end && !IsCommandEnd(*p, nested)) {
        const char *wordStart = p;
        Xtl_Word word = {0};
        word.loc = cursor->loc;
        if (end - p > 3 && memcmp(p, "{*}", 3) == 0 && !IsSpace(p[3]) &&
            !IsCommandEnd(p[3], nested) && !Xtl_LineContinuationEnd(p + 3, end)) {
            word.isExpand = 1;
            p += 3;
        }

        Xtl_WordKind kind = WORD_BARE;
        const char *text = p;
        const char *textEnd;
        if (*p == '{') {
            kind = WORD_BRACED;
            text = p + 1;
            const char *err = ScanBraced(text, end, &textEnd, "missing close-brace");
            if (err) {
                cursor->errorAt = p;
                return err;
            }
            p = textEnd + 1;
        } else if (*p == '"') {
            kind = WORD_QUOTED;
            text = p + 1;
            const char *err = ScanText(text, end, &textEnd, QUOTED_TEXT, nested, depth,
                                         &cursor->incomplete, &cursor->errorAt);
            if (err) return err;
            if (textEnd == end) {
                cursor->errorAt = p;
                return "missing \"";
            }
            p = textEnd + 1;
        } else {
            const char *err = ScanText(text, end, &textEnd, BARE_TEXT, nested, depth,
                                         &cursor->incomplete, &cursor->errorAt);
            if (err) return err;
            p = textEnd;
        }
        cursor->commandEnd = p;
        const char *next = SkipSpaces(p, end, &cursor->incomplete);
        if (next == p && p < end && !IsCommandEnd(*p, nested)) {
            cursor->errorAt = p;
            return kind == WORD_BRACED ? "extra characters after close-brace"
                                       : "extra characters after close-quote";
        }
        if (cmd) {
            Xtl_Loc segLoc = word.loc;
            if (word.isExpand) {
                if (AddSegment(&word, WORD_BRACED, wordStart + 1, wordStart + 2, segLoc) != 0) {
                    FreeWord(&word);
                    return "out of memory";
                }
                segLoc.column += 3;
            }
            word.allBraced = !word.isExpand && kind == WORD_BRACED;
            if (AddSegment(&word, kind, text, textEnd, segLoc) != 0 || AddWord(cmd, word) != 0) {
                FreeWord(&word);
                return "out of memory";
            }
            Advance(cursor, next);
        }
        p = next;
    }
    if (cmd) Advance(cursor, p < end ? p + 1 : p);
    else cursor->next = p;
    return NULL;
}

static const char *ScanBracket(const char *start, const char *end,
                               const char **after, const char **completePrefix,
                                int depth, int *incomplete, const char **errorAt) {
    if (errorAt) *errorAt = start;
    if (completePrefix) *completePrefix = start + 1;
    if (depth > MAX_PARSE_NESTING) return "too many nested substitutions";
    Xtl_ParseCursor cursor = {.next = start + 1, .end = end};
    for (;;) {
        const char *err = ScanCommand(&cursor, NULL, 1, depth);
        if (err) {
            if (incomplete) *incomplete = cursor.incomplete;
            if (errorAt && cursor.errorAt) *errorAt = cursor.errorAt;
            return err;
        }
        if (cursor.next == end) return "missing close-bracket";
        if (*cursor.next == ']' && !cursor.incomplete) {
            *after = cursor.next + 1;
            return NULL;
        }
        cursor.next++;
        if (completePrefix) *completePrefix = cursor.next;
    }
}

const char *Xtl_ScanVariable(const char *start, const char *end, Xtl_VarSpan *span) {
    return ScanVariable(start, end, span, 0, NULL, NULL);
}

const char *Xtl_ScanBracket(const char *start, const char *end, const char **after,
                            const char **completePrefix) {
    return ScanBracket(start, end, after, completePrefix, 0, NULL, NULL);
}

const char *Xtl_ScanExprWord(const char *start, const char *end, const char **after,
                            const char **errorAt) {
    *errorAt = start;
    switch (*start) {
    case '$': {
        Xtl_VarSpan variable;
        const char *error = ScanVariable(start, end, &variable, 0, NULL, errorAt);
        if (!error) *after = variable.end;
        return error;
    }
    case '[':
        return ScanBracket(start, end, after, NULL, 0, NULL, errorAt);
    case '{': {
        const char *err = ScanBraced(start + 1, end, after, "missing close-brace");
        if (err) return err;
        ++*after;
        return NULL;
    }
    default: {
        const char *error = ScanText(start + 1, end, after, QUOTED_TEXT, 0, 0, NULL, errorAt);
        if (error) return error;
        if (*after == end) {
            *errorAt = start;
            return "missing \"";
        }
        ++*after;
        return NULL;
    }
    }
}

int Xtl_ParseNext(Xtl_ParseCursor *cursor, Xtl_Command *cmd) {
    memset(cmd, 0, sizeof(*cmd));
    cursor->error = ScanCommand(cursor, cmd, 0, 0);
    if (cursor->error) {
        Xtl_Loc loc = cmd->loc;
        Xtl_CommandFree(cmd);
        cmd->loc = loc;
        return -1;
    }
    return cmd->nwords != 0;
}

int Xtl_ScriptComplete(const char *src, size_t len) {
    Xtl_ParseCursor cursor = {.next = src, .end = src + len};
    while (cursor.next < cursor.end) {
        const char *error = ScanCommand(&cursor, NULL, 0, 0);
        if (error) return !cursor.incomplete && strncmp(error, "missing ", 8) != 0;
        if (cursor.next < cursor.end) cursor.next++;
    }
    return !cursor.incomplete;
}

int Xtl_ParseScript(const char *src, size_t len, Xtl_Script *out, char **errMsg) {
    Xtl_ScriptInit(out);
    if (errMsg) *errMsg = NULL;
    if (!src && len != 0) {
        if (errMsg) *errMsg = dt_strdup("can't parse a NULL pointer");
        return -1;
    }
    if (!src) src = "";
    if (len == (size_t)-1) len = strlen(src);
    Xtl_ParseCursor cursor = {.next = src, .end = src + len, .loc = {NULL, 1, 1}};
    Xtl_Command cmd;
    int status;
    while ((status = Xtl_ParseNext(&cursor, &cmd)) > 0) {
        if (out->ncmds == out->cap) {
            size_t cap = out->cap ? out->cap * 2 : 8;
            Xtl_Command *cmds = dt_realloc(out->cmds, sizeof(*cmds) * cap);
            if (!cmds) {
                Xtl_CommandFree(&cmd);
                cursor.error = "out of memory";
                status = -1;
                break;
            }
            out->cmds = cmds;
            out->cap = cap;
        }
        out->cmds[out->ncmds++] = cmd;
    }
    if (status < 0) {
        Xtl_ScriptFree(out);
        if (errMsg) *errMsg = dt_strdup(cursor.error);
    }
    return status;
}
