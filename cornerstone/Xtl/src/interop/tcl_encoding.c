/* Built-in codecs, user-defined codecs and Tcl encoding data files. */
#include "tcl.h"
#include "xtl_tcl_encoding.h"
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <pwd.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct Tcl_Encoding_ {
    const char *name;
    int kind;
    Tcl_EncodingType type;
    unsigned refs;
    struct Tcl_Encoding_ *next;
};
enum { UTF8, UNICODE, LATIN1, ASCII, CUSTOM, TABLE, ESCAPE };
static struct Tcl_Encoding_ codecs[] = {
    {.name="utf-8", .kind=UTF8}, {.name="unicode", .kind=UNICODE},
    {.name="iso8859-1", .kind=LATIN1}, {.name="ascii", .kind=ASCII}
};
static Tcl_Encoding systemEncoding = &codecs[0];
static Tcl_Encoding customEncodings;
/* System-name borrows have no token for the caller to retain. Intern only
 * names selected as system encodings, so a concurrent replacement cannot
 * invalidate a returned pointer. Entries live until process termination. */
typedef struct SystemName {
    struct SystemName *next;
    char value[];
} SystemName;
static SystemName *systemNames;
static const char *systemEncodingName = "utf-8";
static atomic_flag registryLock = ATOMIC_FLAG_INIT;
/* Store bytes rather than sharing a mutable Tcl_Obj across threads. */
static char *searchPath;
static pthread_once_t pathKeyOnce = PTHREAD_ONCE_INIT;
static pthread_key_t pathKey;
static int pathKeyError;

typedef struct TableCodec {
    char format;
    uint16_t fallback;
    unsigned char lead[256];
    uint16_t toUnicode[65536], fromUnicode[65536];
} TableCodec;

typedef struct EscapeSequence {
    size_t length;
    unsigned char bytes[255];
} EscapeSequence;

typedef struct EscapeMode {
    EscapeSequence shift;
    Tcl_Encoding codec;
} EscapeMode;

typedef struct EscapeCodec {
    EscapeSequence init, final;
    EscapeMode *modes;
    size_t count, maxSequence;
} EscapeCodec;

static void lockRegistry(void) {
    while (atomic_flag_test_and_set_explicit(&registryLock, memory_order_acquire)) {}
}
static void unlockRegistry(void) {
    atomic_flag_clear_explicit(&registryLock, memory_order_release);
}

static void error(Tcl_Interp *ip, const char *s) {
    if (ip) Tcl_SetObjResult(ip, Tcl_NewStringObj(s, -1));
}
static int dynamicCodec(Tcl_Encoding enc) {
    return enc->kind >= CUSTOM;
}

static void releasePathObject(void *data) {
    Tcl_DecrRefCount(data);
}

static void createPathKey(void) {
    pathKeyError = pthread_key_create(&pathKey, releasePathObject);
}

static char *pathSnapshot(void) {
    lockRegistry();
    if (!searchPath) {
        const char *library = getenv("TCL_LIBRARY");
        if (library && *library) {
            Tcl_DString dir;
            Tcl_DStringInit(&dir);
            Tcl_DStringAppend(&dir, library, -1);
            Tcl_DStringAppend(&dir, "/encoding", -1);
            const char *item = Tcl_DStringValue(&dir);
            char *list = Tcl_Merge(1, &item);
            if (list) {
                searchPath = strdup(list);
                Tcl_Free(list);
            }
            Tcl_DStringFree(&dir);
        } else {
            searchPath = strdup("");
        }
    }
    char *snapshot = searchPath ? strdup(searchPath) : NULL;
    unlockRegistry();
    return snapshot;
}

Tcl_Obj *Tcl_GetEncodingSearchPath(void) {
    pthread_once(&pathKeyOnce, createPathKey);
    if (pathKeyError) return NULL;
    char *path = pathSnapshot();
    if (!path) return NULL;
    Tcl_Obj *old = pthread_getspecific(pathKey);
    Tcl_Obj *obj = old && !strcmp(Tcl_GetString(old), path) ? old :
        Tcl_NewStringObj(path, -1);
    free(path);
    if (!obj || obj == old) return obj;
    Tcl_IncrRefCount(obj);
    if (pthread_setspecific(pathKey, obj)) {
        Tcl_DecrRefCount(obj);
        return NULL;
    }
    if (old) Tcl_DecrRefCount(old);
    return obj;
}

int Tcl_SetEncodingSearchPath(Tcl_Obj *path) {
    Tcl_Size length, count;
    if (!path || Tcl_ListObjLength(NULL, path, &count) != TCL_OK) return TCL_ERROR;
    const char *value = Tcl_GetStringFromObj(path, &length);
    if (memchr(value, '\0', (size_t)length)) return TCL_ERROR;
    char *copy = strdup(value);
    if (!copy) return TCL_ERROR;
    lockRegistry();
    char *old = searchPath;
    searchPath = copy;
    unlockRegistry();
    free(old);
    return TCL_OK;
}

static Tcl_Encoding registeredCodec(const char *name) {
    for (Tcl_Encoding e = customEncodings; e; e = e->next) {
        if (!strcmp(name, e->name)) { ++e->refs; return e; }
    }
    for (size_t i = 0; i < sizeof(codecs)/sizeof(codecs[0]); ++i)
        if (!strcmp(name, codecs[i].name)) return &codecs[i];
    return NULL;
}

static Tcl_Encoding loadCodec(const char *, const char *const *, Tcl_Size, int, int *);

Tcl_Encoding Tcl_GetEncoding(Tcl_Interp *ip, const char *name) {
    Tcl_Encoding enc;
    lockRegistry();
    if (name) enc = registeredCodec(name);
    else {
        enc = systemEncoding;
        if (dynamicCodec(enc)) ++enc->refs;
    }
    unlockRegistry();
    if (enc) return enc;
    int invalid = 0;
    char *path = pathSnapshot();
    const char **dirs;
    Tcl_Size count;
    if (path && Tcl_SplitList(NULL, path, &count, &dirs) == TCL_OK) {
        enc = loadCodec(name, dirs, count, 0, &invalid);
        Tcl_Free(dirs);
    }
    free(path);
    if (enc) return enc;
    if (ip) {
        Tcl_DString ds;
        Tcl_DStringInit(&ds);
        Tcl_DStringAppend(&ds, invalid ? "invalid encoding file \"" : "unknown encoding \"", -1);
        Tcl_DStringAppend(&ds, name, -1);
        Tcl_DStringAppend(&ds, "\"", -1);
        error(ip, Tcl_DStringValue(&ds));
        Tcl_DStringFree(&ds);
        Tcl_SetErrorCode(ip, "TCL", "LOOKUP", "ENCODING", name, NULL);
    }
    return NULL;
}
void Tcl_FreeEncoding(Tcl_Encoding enc) {
    Tcl_Encoding *p;
    if (!enc || !dynamicCodec(enc)) return;
    lockRegistry();
    if (--enc->refs) { unlockRegistry(); return; }
    for (p = &customEncodings; *p && *p != enc; p = &(*p)->next) {}
    if (*p) *p = enc->next;
    unlockRegistry();
    if (enc->type.freeProc) enc->type.freeProc(enc->type.clientData);
    free((char *)enc->name);
    free(enc);
}
Tcl_Encoding Tcl_CreateEncoding(const Tcl_EncodingType *type) {
    Tcl_Encoding e, *p;
    size_t n;
    char *name;
    if (!type || !type->encodingName || !type->toUtfProc ||
        !type->fromUtfProc || (type->nullSize != 1 && type->nullSize != 2))
        return NULL;
    n = strlen(type->encodingName);
    name = malloc(n + 1);
    e = calloc(1, sizeof(*e));
    if (!name || !e) { free(name); free(e); return NULL; }
    memcpy(name, type->encodingName, n + 1);
    e->name = name;
    e->kind = CUSTOM;
    e->type = *type;
    e->type.encodingName = name;
    e->refs = 1;
    lockRegistry();
    for (p = &customEncodings; *p; p = &(*p)->next) {
        if (!strcmp((*p)->name, name)) { *p = (*p)->next; break; }
    }
    e->next = customEncodings;
    customEncodings = e;
    unlockRegistry();
    return e;
}

static int hexValue(const char *text, size_t width) {
    int value = 0;
    for (size_t i = 0; i < width; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c >= '0' && c <= '9') value = 16 * value + c - '0';
        else if (c >= 'a' && c <= 'f') value = 16 * value + c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') value = 16 * value + c - 'A' + 10;
        else return -1;
    }
    return value;
}

/* Encoding files are ASCII text; escape strings themselves use Tcl list syntax. */
static char *encodingLine(FILE *file, char **buf, size_t *cap) {
    ssize_t n;
    while ((n = getline(buf, cap, file)) >= 0) {
        char *line = *buf;
        if (memchr(line, '\0', (size_t)n)) return line + n;
        while (n && isspace((unsigned char)line[n - 1])) line[--n] = '\0';
        while (isspace((unsigned char)*line)) ++line;
        if (*line && *line != '#') return line;
    }
    return NULL;
}

static int readTable(FILE *file, TableCodec *table) {
    char *buf = NULL, *line;
    size_t cap = 0;
    unsigned fallback, symbol, pages;
    char extra;
    int ok = 0;
    line = encodingLine(file, &buf, &cap);
    if (!line || sscanf(line, "%4x %1u %3u %c", &fallback, &symbol, &pages, &extra) != 3 ||
        fallback > 65535 || symbol > 1 || pages > 256 ||
        (table->format == 'S' && (pages != 1 || fallback > 255)))
        goto done;
    table->fallback = (uint16_t)fallback;
    for (unsigned i = 0; i < pages; ++i) {
        line = encodingLine(file, &buf, &cap);
        int page = line && strlen(line) == 2 ? hexValue(line, 2) : -1;
        if (page < 0 || table->lead[page] || (table->format == 'S' && page))
            goto done;
        table->lead[page] = 1;
        for (int row = 0; row < 16; ++row) {
            line = encodingLine(file, &buf, &cap);
            if (!line || strlen(line) != 64) goto done;
            for (int col = 0; col < 16; ++col) {
                int cp = hexValue(line + 4 * col, 4);
                if (cp < 0) goto done;
                table->toUnicode[256 * page + 16 * row + col] = (uint16_t)cp;
            }
        }
    }
    for (unsigned i = 1; i < 65536; ++i) {
        uint16_t cp = table->toUnicode[i];
        if (cp) table->fromUnicode[cp] = (uint16_t)i;
    }
    if (symbol) {
        /* A symbol font also accepts the character's original byte value. */
        for (unsigned i = 1; i < 256; ++i)
            if (table->toUnicode[i])
                table->fromUnicode[i] = (uint16_t)i;
    }
    line = encodingLine(file, &buf, &cap);
    if (line) {
        if (strcmp(line, "R")) goto done;
        while ((line = encodingLine(file, &buf, &cap))) {
            if (strlen(line) < 9 || !isspace((unsigned char)line[4])) goto done;
            int code = hexValue(line, 4);
            if (code < 0) goto done;
            line += 4;
            while (*line) {
                while (isspace((unsigned char)*line)) ++line;
                if (strlen(line) < 4) goto done;
                int cp = hexValue(line, 4);
                if (cp < 0 || (line[4] && !isspace((unsigned char)line[4]))) goto done;
                table->fromUnicode[cp] = (uint16_t)code;
                line += 4;
            }
        }
    }
    ok = feof(file) && !ferror(file);
done:
    free(buf);
    return ok;
}

static void freeEscape(void *data) {
    EscapeCodec *codec = data;
    for (size_t i = 0; i < codec->count; ++i)
        Tcl_FreeEncoding(codec->modes[i].codec);
    free(codec->modes);
    free(codec);
}

static int setSequence(EscapeSequence *sequence, const char *value) {
    size_t n = strlen(value);
    if (n > sizeof(sequence->bytes)) return 0;
    memcpy(sequence->bytes, value, n);
    sequence->length = n;
    return 1;
}

static int readEscape(FILE *file, EscapeCodec *codec,
                      const char *const *dirs, Tcl_Size dirCount) {
    char *buf = NULL, *line;
    size_t cap = 0, modeCap = 0;
    int ok = 0;
    while ((line = encodingLine(file, &buf, &cap))) {
        const char **words;
        Tcl_Size count;
        if (Tcl_SplitList(NULL, line, &count, &words) != TCL_OK) goto done;
        int parsed = 0;
        if (count == 2) {
            const char *option = words[0], *value = words[1];
            if (!strcmp(option, "name")) parsed = 1;
            else if (!strcmp(option, "init")) parsed = setSequence(&codec->init, value);
            else if (!strcmp(option, "final")) parsed = setSequence(&codec->final, value);
            else if (*value) {
                if (codec->count == modeCap) {
                    if (modeCap > SIZE_MAX / 2 / sizeof(EscapeMode)) {
                        Tcl_Free(words);
                        goto done;
                    }
                    modeCap = modeCap ? modeCap * 2 : 8;
                    EscapeMode *modes = realloc(codec->modes, modeCap * sizeof(*modes));
                    if (!modes) { Tcl_Free(words); goto done; }
                    codec->modes = modes;
                }
                EscapeMode *mode = &codec->modes[codec->count];
                if (setSequence(&mode->shift, value)) {
                    int invalid = 0;
                    mode->codec = loadCodec(option, dirs, dirCount, 1, &invalid);
                    if (mode->codec) {
                        ++codec->count;
                        parsed = 1;
                        if (mode->shift.length > codec->maxSequence)
                            codec->maxSequence = mode->shift.length;
                    }
                }
            }
        }
        Tcl_Free(words);
        if (!parsed) goto done;
    }
    if (codec->init.length > codec->maxSequence) codec->maxSequence = codec->init.length;
    if (codec->final.length > codec->maxSequence) codec->maxSequence = codec->final.length;
    ok = codec->count && feof(file) && !ferror(file);
done:
    free(buf);
    return ok;
}

static FILE *openCodec(const char *name, const char *const *dirs, Tcl_Size count) {
    for (Tcl_Size i = 0; i < count; ++i) {
        Tcl_DString dir, path;
        const char *base = Tcl_TranslateFileName(NULL, dirs[i], &dir);
        Tcl_DStringInit(&path);
        if (base) {
            Tcl_DStringAppend(&path, *base ? base : ".", -1);
            Tcl_DStringAppend(&path, "/", 1);
            Tcl_DStringAppend(&path, name, -1);
            Tcl_DStringAppend(&path, ".enc", 4);
        }
        int fd = base ? open(Tcl_DStringValue(&path), O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;
        Tcl_DStringFree(&path);
        Tcl_DStringFree(&dir);
        if (fd < 0) continue;
        struct stat st;
        FILE *file = NULL;
        if (!fstat(fd, &st) && S_ISREG(st.st_mode)) file = fdopen(fd, "r");
        if (file) return file;
        close(fd);
    }
    return NULL;
}

static Tcl_Encoding loadCodec(const char *name, const char *const *dirs,
                              Tcl_Size count, int tableOnly, int *invalid) {
    lockRegistry();
    Tcl_Encoding current = registeredCodec(name);
    unlockRegistry();
    if (current) {
        if (!tableOnly || current->kind == TABLE || current->kind == ASCII ||
            current->kind == LATIN1) return current;
        Tcl_FreeEncoding(current);
        return NULL;
    }
    if (!*name || strchr(name, '/')) return NULL;
    FILE *file = openCodec(name, dirs, count);
    if (!file) return NULL;
    char *buf = NULL;
    size_t cap = 0;
    const char *line = encodingLine(file, &buf, &cap);
    char format = line && strlen(line) == 1 ? line[0] : '\0';
    free(buf);
    Tcl_Encoding enc = calloc(1, sizeof(*enc));
    if (enc) enc->name = strdup(name);
    if (enc && enc->name && (format == 'S' || format == 'D' || format == 'M')) {
        TableCodec *table = calloc(1, sizeof(*table));
        if (table) {
            table->format = format;
            if (readTable(file, table)) {
                enc->kind = TABLE;
                enc->type.clientData = table;
                enc->type.freeProc = free;
                enc->type.nullSize = format == 'D' ? 2 : 1;
            } else free(table);
        }
    } else if (enc && enc->name && format == 'E' && !tableOnly) {
        EscapeCodec *escape = calloc(1, sizeof(*escape));
        if (escape) {
            if (readEscape(file, escape, dirs, count)) {
                enc->kind = ESCAPE;
                enc->type.clientData = escape;
                enc->type.freeProc = freeEscape;
                enc->type.nullSize = 1;
            } else freeEscape(escape);
        }
    }
    fclose(file);
    if (!enc || !enc->kind) {
        if (enc) free((char *)enc->name);
        free(enc);
        *invalid = 1;
        return NULL;
    }
    enc->refs = 1;
    lockRegistry();
    current = registeredCodec(name);
    /* A concurrent lookup may have loaded the same file while parsing. */
    if (!current) {
        enc->next = customEncodings;
        customEncodings = enc;
    }
    unlockRegistry();
    if (!current) return enc;
    Tcl_FreeEncoding(enc);
    if (tableOnly && current->kind != TABLE && current->kind != ASCII &&
        current->kind != LATIN1) {
        Tcl_FreeEncoding(current);
        return NULL;
    }
    return current;
}
static void retainEncoding(Tcl_Encoding enc) {
    if (!dynamicCodec(enc)) return;
    lockRegistry();
    ++enc->refs;
    unlockRegistry();
}

static void freeEncodingRep(Tcl_Obj *);
static void dupEncodingRep(Tcl_Obj *, Tcl_Obj *);
static const Tcl_ObjType encodingObjType = {
    .name = "encoding",
    .freeIntRepProc = freeEncodingRep,
    .dupIntRepProc = dupEncodingRep
};

static void freeEncodingRep(Tcl_Obj *obj) {
    Tcl_FreeEncoding(Tcl_FetchInternalRep(obj, &encodingObjType)->otherValuePtr);
}

static void dupEncodingRep(Tcl_Obj *source, Tcl_Obj *dest) {
    Tcl_ObjInternalRep rep = *Tcl_FetchInternalRep(source, &encodingObjType);
    retainEncoding(rep.otherValuePtr);
    Tcl_StoreInternalRep(dest, &encodingObjType, &rep);
}

int Tcl_GetEncodingFromObj(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Encoding *out) {
    Tcl_ObjInternalRep *cached = Tcl_FetchInternalRep(obj, &encodingObjType);
    Tcl_Encoding enc;
    if (cached) enc = cached->otherValuePtr;
    else {
        enc = Tcl_GetEncoding(ip, Tcl_GetString(obj));
        if (!enc) return TCL_ERROR;
        Tcl_ObjInternalRep rep = {.otherValuePtr = enc};
        Tcl_StoreInternalRep(obj, &encodingObjType, &rep);
    }
    retainEncoding(enc);
    *out = enc;
    return TCL_OK;
}
const char *Tcl_GetEncodingName(Tcl_Encoding enc) {
    const char *name;
    if (enc) return enc->name;
    lockRegistry();
    name = systemEncodingName;
    unlockRegistry();
    return name;
}
static int appendEncodingName(Tcl_Interp *ip, Tcl_Obj *list, Tcl_Obj *seen,
                              const char *name, Tcl_Size length) {
    Tcl_Obj *item = Tcl_NewStringObj(name, length), *previous;
    if (!item) return TCL_ERROR;
    Tcl_IncrRefCount(item);
    int result = Tcl_DictObjGet(ip, seen, item, &previous);
    if (result == TCL_OK && !previous) {
        result = Tcl_DictObjPut(ip, seen, item, item);
        if (result == TCL_OK) result = Tcl_ListObjAppendElement(ip, list, item);
    }
    Tcl_DecrRefCount(item);
    return result;
}

static int appendFileNames(Tcl_Interp *ip, Tcl_Obj *list, Tcl_Obj *seen) {
    char *path = pathSnapshot();
    const char **dirs;
    Tcl_Size count;
    int result = path ? Tcl_SplitList(ip, path, &count, &dirs) : TCL_ERROR;
    free(path);
    if (result != TCL_OK) return result;
    for (Tcl_Size i = 0; i < count && result == TCL_OK; ++i) {
        Tcl_DString dir;
        const char *base = Tcl_TranslateFileName(NULL, dirs[i], &dir);
        DIR *stream = base ? opendir(*base ? base : ".") : NULL;
        Tcl_DStringFree(&dir);
        if (!stream) continue;
        struct dirent *entry;
        while (result == TCL_OK && (entry = readdir(stream))) {
            size_t n = strlen(entry->d_name);
            struct stat st;
            if (n <= 4 || strcmp(entry->d_name + n - 4, ".enc") ||
                fstatat(dirfd(stream), entry->d_name, &st, 0) || !S_ISREG(st.st_mode))
                continue;
            result = appendEncodingName(ip, list, seen, entry->d_name, (Tcl_Size)n - 4);
        }
        closedir(stream);
    }
    Tcl_Free(dirs);
    return result;
}

void Tcl_GetEncodingNames(Tcl_Interp *ip) {
    SystemName *snapshot = NULL, *entry;
    Tcl_Obj *list, *seen;
    int failed = 0;
    /* Snapshot the registry while names are protected; object operations and
     * interpreter result updates happen after releasing the registry lock. */
    lockRegistry();
    for (Tcl_Encoding e = customEncodings; e; e = e->next) {
        size_t len = strlen(e->name);
        entry = len <= SIZE_MAX - sizeof(*entry) - 1
            ? malloc(sizeof(*entry) + len + 1) : NULL;
        if (!entry) { failed = 1; break; }
        memcpy(entry->value, e->name, len + 1);
        entry->next = snapshot;
        snapshot = entry;
    }
    unlockRegistry();
    list = failed ? NULL : Tcl_NewListObj(0, NULL);
    seen = list ? Tcl_NewDictObj() : NULL;
    if (!list || !seen) failed = 1;
    if (list) Tcl_IncrRefCount(list);
    if (seen) Tcl_IncrRefCount(seen);
    for (size_t i = 0; !failed && i < sizeof(codecs)/sizeof(codecs[0]); ++i)
        failed = appendEncodingName(ip, list, seen, codecs[i].name, -1) != TCL_OK;
    for (entry = snapshot; !failed && entry; entry = entry->next)
        failed = appendEncodingName(ip, list, seen, entry->value, -1) != TCL_OK;
    if (!failed) failed = appendFileNames(ip, list, seen) != TCL_OK;
    while (snapshot) {
        entry = snapshot->next;
        free(snapshot);
        snapshot = entry;
    }
    if (failed) error(ip, "out of memory");
    else Tcl_SetObjResult(ip, list);
    if (seen) Tcl_DecrRefCount(seen);
    if (list) Tcl_DecrRefCount(list);
}
Tcl_Size Tcl_GetEncodingNulLength(Tcl_Encoding enc) {
    int acquired = !enc;
    if (acquired) enc = Tcl_GetEncoding(NULL, NULL);
    Tcl_Size length = dynamicCodec(enc) ? enc->type.nullSize : enc->kind == UNICODE ? 2 : 1;
    if (acquired) Tcl_FreeEncoding(enc);
    return length;
}
int Tcl_SetSystemEncoding(Tcl_Interp *ip, const char *name) {
    Tcl_Encoding enc = Tcl_GetEncoding(ip, name ? name : "utf-8");
    Tcl_Encoding old;
    const char *stableName = NULL;
    SystemName *entry;
    if (!enc) return TCL_ERROR;
    lockRegistry();
    for (size_t i = 0; i < sizeof(codecs)/sizeof(codecs[0]); ++i) {
        if (!strcmp(enc->name, codecs[i].name)) {
            stableName = codecs[i].name;
            break;
        }
    }
    for (entry = systemNames; !stableName && entry; entry = entry->next)
        if (!strcmp(enc->name, entry->value)) stableName = entry->value;
    if (!stableName) {
        size_t len = strlen(enc->name);
        if (len <= SIZE_MAX - sizeof(*entry) - 1)
            entry = malloc(sizeof(*entry) + len + 1);
        else
            entry = NULL;
        if (!entry) {
            unlockRegistry();
            Tcl_FreeEncoding(enc);
            error(ip, "out of memory");
            return TCL_ERROR;
        }
        memcpy(entry->value, enc->name, len + 1);
        entry->next = systemNames;
        systemNames = entry;
        stableName = entry->value;
    }
    old = systemEncoding;
    systemEncoding = enc;
    systemEncodingName = stableName;
    unlockRegistry();
    Tcl_FreeEncoding(old);
    return TCL_OK;
}

/* Return the width, 0 for a short input buffer, or -1 for malformed input.
 * The caller resolves modified NUL and surrogates according to the profile. */
static int decode(const unsigned char *s, Tcl_Size n, uint32_t *cp) {
    int len, i;
    uint32_t v, min;
    if (!n) return 0;
    if (s[0] < 0x80) { *cp = s[0]; return 1; }
    if (s[0] == 0xc0) {
        if (n < 2) return 0;
        if (s[1] == 0x80) { *cp = 0; return 2; }
        return -1;
    }
    if (s[0] < 0xc0) return n < 3 ? 0 : -1;
    if (s[0] >= 0xc2 && s[0] <= 0xdf) { len=2; v=s[0]&31; min=0x80; }
    else if (s[0] >= 0xe0 && s[0] <= 0xef) { len=3; v=s[0]&15; min=0x800; }
    else if (s[0] >= 0xf0 && s[0] <= 0xf4) { len=4; v=s[0]&7; min=0x10000; }
    else return -1;
    if (n < len) return 0;
    for (i=1; i<len; ++i) {
        if ((s[i]&0xc0) != 0x80) return -1;
        v=(v<<6)|(s[i]&63);
    }
    if (v<min || v>0x10ffff) return -1;
    *cp=v; return len;
}
static int encode(uint32_t c, unsigned char *out, int modified) {
    if (!c && modified) { out[0]=0xc0; out[1]=0x80; return 2; }
    if (c<0x80) { out[0]=(unsigned char)c; return 1; }
    if (c<0x800) { out[0]=0xc0|(c>>6); out[1]=0x80|(c&63); return 2; }
    if (c<0x10000) { out[0]=0xe0|(c>>12); out[1]=0x80|((c>>6)&63); out[2]=0x80|(c&63); return 3; }
    out[0]=0xf0|(c>>18); out[1]=0x80|((c>>12)&63);
    out[2]=0x80|((c>>6)&63); out[3]=0x80|(c&63); return 4;
}
static Tcl_Size slen(const char *s, int width) {
    Tcl_Size n=0;
    if (width==1) return (Tcl_Size)strlen(s);
    while (s[n] || s[n+1]) n+=2;
    return n;
}

static int surrogate(uint32_t cp) {
    return cp >= 0xd800 && cp <= 0xdfff;
}

static int utf16_decode(const char *src, Tcl_Size len, uint32_t *cp) {
    uint16_t first;
    if (len < 2) return 0;
    memcpy(&first, src, sizeof(first));
    *cp = first;
    if (first < 0xd800 || first > 0xdbff) return 2;
    if (len < 4) return 0;
    uint16_t second;
    memcpy(&second, src + 2, sizeof(second));
    if (second < 0xdc00 || second > 0xdfff) return 2;
    *cp = 0x10000 + ((uint32_t)(first - 0xd800) << 10) + (second - 0xdc00);
    return 4;
}

static uint32_t fallback_byte(unsigned char byte) {
    /* Tcl decodes stray C1 bytes using the Windows-1252 assignments. */
    if (byte < 0x80 || byte > 0x9f) return byte;
    char source[] = {(char)byte, 0};
    unsigned short unit;
    Tcl_UtfToChar16(source, &unit);
    return unit;
}

static int tableWidth(Tcl_Encoding enc, unsigned first) {
    if (enc->kind != TABLE) return 1;
    TableCodec *table = enc->type.clientData;
    return table->format == 'D' || (first && table->lead[first]) ? 2 : 1;
}

static uint32_t tableDecode(Tcl_Encoding enc, unsigned code) {
    if (enc->kind == ASCII) return code < 128 ? code : 0;
    if (enc->kind == LATIN1) return code;
    TableCodec *table = enc->type.clientData;
    return table->toUnicode[code];
}

static int tableEncode(Tcl_Encoding enc, uint32_t cp) {
    if (enc->kind == ASCII) return cp < 128 ? (int)cp : -1;
    if (enc->kind == LATIN1) return cp < 256 ? (int)cp : -1;
    TableCodec *table = enc->type.clientData;
    if (!cp) return 0;
    return cp < 65536 && table->fromUnicode[cp] ? table->fromUnicode[cp] : -1;
}

static int tableFallback(Tcl_Encoding enc) {
    return enc->kind == TABLE ? ((TableCodec *)enc->type.clientData)->fallback : '?';
}

static int putCode(Tcl_Encoding enc, int code, char *out, Tcl_Size capacity) {
    int width = code > 255 || (enc->kind == TABLE &&
                               ((TableCodec *)enc->type.clientData)->format == 'D') ? 2 : 1;
    if (capacity < width) return 0;
    if (width == 2) *out++ = (char)(code >> 8);
    *out = (char)code;
    return width;
}

static int readCodepoint(const char *src, Tcl_Size len, int flags, uint32_t *cp) {
    int used = decode((const unsigned char *)src, len, cp);
    if (!used && !(flags & TCL_ENCODING_END)) return TCL_CONVERT_MULTIBYTE;
    if (used <= 0) {
        *cp = !used && (flags & TCL_ENCODING_PROFILE_REPLACE)
            ? 0xfffd : fallback_byte((unsigned char)*src);
        used = 1;
    }
    return used;
}

static int tableConvert(Tcl_Encoding enc, const char *src, Tcl_Size len, int flags,
                        char *dst, Tcl_Size cap, Tcl_Size limit, int toUtf,
                        Tcl_Size *read, Tcl_Size *wrote, Tcl_Size *chars) {
    int profile = flags & (TCL_ENCODING_PROFILE_REPLACE | TCL_ENCODING_PROFILE_TCL8);
    while (*read < len && *chars < limit) {
        const unsigned char *in = (const unsigned char *)src + *read;
        uint32_t cp;
        int used, written;
        if (toUtf) {
            used = tableWidth(enc, in[0]);
            int shortInput = len - *read < used;
            if (shortInput && !(flags & TCL_ENCODING_END)) return TCL_CONVERT_MULTIBYTE;
            unsigned code = used == 2 && !shortInput ? (in[0] << 8) | in[1] : in[0];
            cp = shortInput ? 0 : tableDecode(enc, code);
            if (!cp && (shortInput || in[0])) {
                if (!profile) {
                    /* Tcl reports the trail byte for an unmapped complete pair. */
                    if (!shortInput && used == 2) ++*read;
                    return TCL_CONVERT_SYNTAX;
                }
                if (profile == TCL_ENCODING_PROFILE_REPLACE) cp = 0xfffd;
                else cp = shortInput ? in[0] : fallback_byte(in[0]);
                used = 1;
            }
            unsigned char bytes[4];
            written = encode(cp, bytes, 1);
            if (cap - *wrote < written) return TCL_CONVERT_NOSPACE;
            memcpy(dst + *wrote, bytes, (size_t)written);
        } else {
            used = readCodepoint((const char *)in, len - *read, flags, &cp);
            if (used < 0) return used;
            int code = tableEncode(enc, cp);
            if (code < 0) {
                if (!profile) return TCL_CONVERT_UNKNOWN;
                code = tableFallback(enc);
            }
            written = putCode(enc, code, dst + *wrote, cap - *wrote);
            if (!written) return TCL_CONVERT_NOSPACE;
        }
        *read += used;
        *wrote += written;
        ++*chars;
    }
    return TCL_OK;
}

static int startsSequence(const EscapeSequence *sequence, const char *in, Tcl_Size len) {
    return sequence->length && sequence->bytes[0] == (unsigned char)in[0] &&
        sequence->length <= (size_t)len && !memcmp(sequence->bytes, in, sequence->length);
}

static int escapeToUtf(const EscapeCodec *codec, const char *src, Tcl_Size len, int flags,
                       size_t *mode, char *dst, Tcl_Size cap, Tcl_Size limit,
                       Tcl_Size *read, Tcl_Size *wrote, Tcl_Size *chars) {
    while (*read < len && *chars < limit) {
        const char *in = src + *read;
        Tcl_Size remaining = len - *read;
        uint32_t cp = 0xfffd;
        Tcl_Size used = 0;
        int shift = 0;
        if (startsSequence(&codec->init, in, remaining)) {
            used = (Tcl_Size)codec->init.length;
        } else if (startsSequence(&codec->final, in, remaining)) {
            used = (Tcl_Size)codec->final.length;
        } else {
            shift = (codec->init.length && codec->init.bytes[0] == (unsigned char)*in) ||
                    (codec->final.length && codec->final.bytes[0] == (unsigned char)*in);
            for (size_t i = 0; i < codec->count; ++i) {
                const EscapeSequence *sequence = &codec->modes[i].shift;
                if (sequence->bytes[0] != (unsigned char)*in) continue;
                shift = 1;
                if (startsSequence(sequence, in, remaining)) {
                    used = (Tcl_Size)sequence->length;
                    *mode = i;
                    break;
                }
            }
        }
        if (used) {
            *read += used;
            continue;
        }
        if (shift) {
            /* Tcl consumes one maximum-width control sequence on fallback. */
            used = (Tcl_Size)codec->maxSequence;
        } else {
            Tcl_Encoding enc = codec->modes[*mode].codec;
            const unsigned char *bytes = (const unsigned char *)in;
            used = tableWidth(enc, bytes[0]);
            if (used <= remaining) {
                unsigned code = used == 2 ? (bytes[0] << 8) | bytes[1] : bytes[0];
                cp = tableDecode(enc, code);
            }
        }
        if (used > remaining && !(flags & TCL_ENCODING_END)) return TCL_CONVERT_MULTIBYTE;
        if ((used > remaining || shift) &&
            !(flags & (TCL_ENCODING_PROFILE_TCL8 | TCL_ENCODING_PROFILE_REPLACE)))
            return TCL_CONVERT_SYNTAX;
        if (used > remaining) used = remaining;
        unsigned char bytes[4];
        int written = encode(cp, bytes, 1);
        if (cap - *wrote < written) return TCL_CONVERT_NOSPACE;
        memcpy(dst + *wrote, bytes, (size_t)written);
        *read += used;
        *wrote += written;
        ++*chars;
    }
    return TCL_OK;
}

static int putSequence(const EscapeSequence *sequence, char *dst, Tcl_Size cap,
                       Tcl_Size *wrote) {
    if ((Tcl_Size)sequence->length > cap - *wrote) return TCL_CONVERT_NOSPACE;
    if (sequence->length) memcpy(dst + *wrote, sequence->bytes, sequence->length);
    *wrote += (Tcl_Size)sequence->length;
    return TCL_OK;
}

static int escapeFromUtf(const EscapeCodec *codec, const char *src, Tcl_Size len, int flags,
                         Tcl_EncodingState *state, char *dst, Tcl_Size cap,
                         Tcl_Size *read, Tcl_Size *wrote, Tcl_Size *chars) {
    uintptr_t saved = (uintptr_t)*state;
    /* Reserve the zero state for a stream whose preamble has not been emitted. */
    size_t mode = saved ? saved - 1 : 0;
    if (!saved) {
        int rc = putSequence(&codec->init, dst, cap, wrote);
        if (rc != TCL_OK) return rc;
        *state = (Tcl_EncodingState)(uintptr_t)1;
    }
    while (*read < len) {
        uint32_t cp;
        int used = readCodepoint(src + *read, len - *read, flags, &cp);
        if (used < 0) return used;
        size_t next = mode;
        int code = tableEncode(codec->modes[mode].codec, cp);
        if (code < 0) {
            for (size_t i = 0; i < codec->count; ++i) {
                code = tableEncode(codec->modes[i].codec, cp);
                if (code >= 0) { next = i; break; }
            }
        }
        if (code < 0) {
            if (!(flags & (TCL_ENCODING_PROFILE_TCL8 | TCL_ENCODING_PROFILE_REPLACE)))
                return TCL_CONVERT_UNKNOWN;
            code = tableFallback(codec->modes[mode].codec);
        }
        if (next != mode) {
            int rc = putSequence(&codec->modes[next].shift, dst, cap, wrote);
            if (rc != TCL_OK) return rc;
            mode = next;
            *state = (Tcl_EncodingState)(uintptr_t)(mode + 1);
        }
        int written = putCode(codec->modes[mode].codec, code, dst + *wrote, cap - *wrote);
        if (!written) return TCL_CONVERT_NOSPACE;
        *read += used;
        *wrote += written;
        ++*chars;
    }
    if (flags & TCL_ENCODING_END) {
        if (mode) {
            int rc = putSequence(&codec->modes[0].shift, dst, cap, wrote);
            if (rc != TCL_OK) return rc;
            *state = (Tcl_EncodingState)(uintptr_t)1;
        }
        return putSequence(&codec->final, dst, cap, wrote);
    }
    return TCL_OK;
}

static int convert(Tcl_Interp *ip, Tcl_Encoding enc, const char *src, Tcl_Size len,
        int flags, Tcl_EncodingState *state, char *dst, Tcl_Size cap,
        Tcl_Size *readp, Tcl_Size *wrotep, Tcl_Size *charp, int toUtf) {
    Tcl_Size r=0, w=0, count=0, limit=PTRDIFF_MAX;
    int rc=TCL_OK, term, kind, profile=flags & 0x03000000;
    if (!enc) {
        int result;
        enc = Tcl_GetEncoding(NULL, NULL);
        result = convert(ip, enc, src, len, flags, state, dst, cap,
                         readp, wrotep, charp, toUtf);
        Tcl_FreeEncoding(enc);
        return result;
    }
    kind=enc->kind;
    if ((flags & ~(0x03000000|0x1b)) || profile==0x03000000 ||
        (!toUtf && (flags&TCL_ENCODING_CHAR_LIMIT)) || cap<0) {
        error(ip, "invalid encoding flags or buffer size"); return TCL_ERROR;
    }
    if (!state) flags |= TCL_ENCODING_START|TCL_ENCODING_END;
    else if (flags & TCL_ENCODING_START) *state = NULL;
    if (len<0) len=slen(src, toUtf ? (int)Tcl_GetEncodingNulLength(enc) : 1);
    if (toUtf && (flags&TCL_ENCODING_CHAR_LIMIT) && charp) limit=*charp;
    term=(flags&TCL_ENCODING_NO_TERMINATE) ? 0 : (!toUtf ? (int)Tcl_GetEncodingNulLength(enc) : 1);
    if (kind == TABLE || kind == ESCAPE) {
        Tcl_EncodingState localState = NULL;
        if (!state) state = &localState;
        if (cap < term) rc = TCL_CONVERT_NOSPACE;
        else if (kind == TABLE) {
            rc = tableConvert(enc, src, len, flags, dst, cap - term, limit, toUtf, &r, &w, &count);
        } else if (toUtf) {
            size_t mode = (uintptr_t)*state;
            rc = escapeToUtf(enc->type.clientData, src, len, flags, &mode,
                             dst, cap - term, limit, &r, &w, &count);
            *state = (Tcl_EncodingState)(uintptr_t)mode;
        } else {
            rc = escapeFromUtf(enc->type.clientData, src, len, flags, state,
                               dst, cap - term, &r, &w, &count);
        }
        goto finish;
    }
    if (kind == CUSTOM) {
        Tcl_EncodingState localState = NULL;
        int rr = 0, ww = 0, cc = charp && (flags & TCL_ENCODING_CHAR_LIMIT) ?
            (*charp > INT_MAX ? INT_MAX : (int)*charp) : 0;
        Tcl_EncodingConvertProc *proc = toUtf ? enc->type.toUtfProc : enc->type.fromUtfProc;
        if (len > INT_MAX || cap > INT_MAX) {
            error(ip, "encoding buffer too large");
            return TCL_ERROR;
        }
        if (cap < term) {
            rc = TCL_CONVERT_NOSPACE;
        } else {
            rc = proc(enc->type.clientData, src, (int)len, flags,
                      state ? state : &localState, dst, (int)(cap-term),
                      &rr, &ww, &cc);
            if (rr < 0 || rr > len || ww < 0 || ww > cap-term || cc < 0) {
                error(ip, "invalid encoding callback result");
                return TCL_ERROR;
            }
        }
        if (term && cap-ww >= term) memset(dst+ww, 0, (size_t)term);
        if (readp) *readp = rr;
        if (wrotep) *wrotep = ww;
        if (charp) *charp = cc;
        return rc;
    }
    while (r<len && count<limit) {
        uint32_t cp=0;
        int used, written;
        unsigned char bytes[8];
        if (toUtf && (kind==LATIN1 || kind==ASCII)) {
            unsigned char byte = (unsigned char)src[r];
            if (kind == ASCII && byte >= 128) {
                if (profile == TCL_ENCODING_PROFILE_STRICT) {
                    rc = TCL_CONVERT_SYNTAX;
                    break;
                }
                cp = profile == TCL_ENCODING_PROFILE_REPLACE ? 0xfffd : fallback_byte(byte);
            } else cp = byte;
            used=1;
        }
        else if (toUtf && kind==UNICODE) {
            used = utf16_decode(src + r, len - r, &cp);
        } else {
            used = decode((const unsigned char *)src + r, len - r, &cp);
        }
        if (used == 0 && !(flags & TCL_ENCODING_END)) {
            rc = TCL_CONVERT_MULTIBYTE;
            break;
        }
        if (used <= 0) {
            if (toUtf && profile == TCL_ENCODING_PROFILE_STRICT) {
                rc = TCL_CONVERT_SYNTAX;
                break;
            }
            if (toUtf && kind == UNICODE) {
                /* An unmatched high surrogate was already decoded; an odd
                 * trailing byte has no corresponding UTF-16 unit. */
                used = len - r >= 2 ? 2 : 1;
                if (used == 1) cp = 0xfffd;
            } else {
                cp = (profile == TCL_ENCODING_PROFILE_REPLACE && (toUtf || used == 0))
                    ? 0xfffd : fallback_byte((unsigned char)src[r]);
                used = 1;
            }
        }
        if (surrogate(cp) || (toUtf && kind == UTF8 && cp == 0 && used == 2)) {
            if (profile == TCL_ENCODING_PROFILE_STRICT) {
                rc = toUtf ? TCL_CONVERT_SYNTAX : TCL_CONVERT_UNKNOWN;
                break;
            }
            if (profile == TCL_ENCODING_PROFILE_REPLACE) cp = 0xfffd;
        }
        if (toUtf) written=encode(cp,bytes,1);
        else if (kind==UTF8) written=encode(cp,bytes,0);
        else if (kind==LATIN1 || kind==ASCII) {
            if (cp>(kind==ASCII ? 127u : 255u)) {
                if (profile==TCL_ENCODING_PROFILE_STRICT) { rc=TCL_CONVERT_UNKNOWN; break; }
                cp='?';
            }
            bytes[0]=(unsigned char)cp; written=1;
        } else {
            if (cp>0xffff) {
                uint16_t a=(uint16_t)(0xd800+((cp-0x10000)>>10));
                uint16_t b=(uint16_t)(0xdc00+((cp-0x10000)&1023));
                memcpy(bytes,&a,2); memcpy(bytes+2,&b,2); written=4;
            } else { uint16_t u=(uint16_t)cp; memcpy(bytes,&u,2); written=2; }
        }
        if (cap-w < written+term) { rc=TCL_CONVERT_NOSPACE; break; }
        memcpy(dst+w,bytes,(size_t)written); r+=used; w+=written; ++count;
    }
finish:
    if (term && cap-w>=term) memset(dst+w,0,(size_t)term);
    else if (term && rc==TCL_OK) rc=TCL_CONVERT_NOSPACE;
    if (readp) *readp=r;
    if (wrotep) *wrotep=w;
    if (charp) *charp=count;
    return rc;
}
int Tcl_ExternalToUtfEx(Tcl_Interp *i,Tcl_Encoding e,const char *s,Tcl_Size n,int f,Tcl_EncodingState *st,char *d,Tcl_Size z,Tcl_Size *r,Tcl_Size *w,Tcl_Size *c) {
    return convert(i,e,s,n,f,st,d,z,r,w,c,1);
}
int Tcl_UtfToExternalEx(Tcl_Interp *i,Tcl_Encoding e,const char *s,Tcl_Size n,int f,Tcl_EncodingState *st,char *d,Tcl_Size z,Tcl_Size *r,Tcl_Size *w,Tcl_Size *c) {
    return convert(i,e,s,n,f,st,d,z,r,w,c,0);
}
static int legacy(Tcl_Interp *i,Tcl_Encoding e,const char *s,Tcl_Size n,int f,Tcl_EncodingState *st,char *d,Tcl_Size z,int *r,int *w,int *c,int toUtf) {
    Tcl_Size rr=0,ww=0,cc=(c && (f&TCL_ENCODING_CHAR_LIMIT)) ? *c : 0;
    int rc=convert(i,e,s,n,f,st,d,z,&rr,&ww,c ? &cc : NULL,toUtf);
    if (rr>INT_MAX || ww>INT_MAX || cc>INT_MAX) return TCL_ERROR;
    if (r) *r=(int)rr;
    if (w) *w=(int)ww;
    if (c) *c=(int)cc;
    return rc;
}
int Tcl_ExternalToUtf(Tcl_Interp *i,Tcl_Encoding e,const char *s,Tcl_Size n,int f,Tcl_EncodingState *st,char *d,Tcl_Size z,int *r,int *w,int *c) { return legacy(i,e,s,n,f,st,d,z,r,w,c,1); }
int Tcl_UtfToExternal(Tcl_Interp *i,Tcl_Encoding e,const char *s,Tcl_Size n,int f,Tcl_EncodingState *st,char *d,Tcl_Size z,int *r,int *w,int *c) { return legacy(i,e,s,n,f,st,d,z,r,w,c,0); }

static int dconvert(Tcl_Interp *i,Tcl_Encoding e,const char *s,Tcl_Size n,int f,Tcl_DString *d,Tcl_Size *idx,int toUtf) {
    Tcl_Size pos=0;
    Tcl_EncodingState state = NULL;
    int start = TCL_ENCODING_START;
    char buf[512]; int rc;
    if (!e) {
        e = Tcl_GetEncoding(NULL, NULL);
        rc = dconvert(i,e,s,n,f,d,idx,toUtf);
        Tcl_FreeEncoding(e);
        return rc;
    }
    Tcl_DStringInit(d);
    if (n<0) n=slen(s,toUtf && Tcl_GetEncodingNulLength(e)==2 ? 2 : 1);
    if (f != TCL_ENCODING_PROFILE_STRICT && f != TCL_ENCODING_PROFILE_TCL8 &&
        f != TCL_ENCODING_PROFILE_REPLACE) {
        error(i, "invalid encoding flags");
        return TCL_ERROR;
    }
    do {
        Tcl_Size r = 0, w = 0;
        rc=convert(i,e,s+pos,n-pos,f|TCL_ENCODING_END|start,&state,buf,sizeof(buf),&r,&w,NULL,toUtf);
        if (rc == TCL_ERROR) break;
        start = 0;
        Tcl_DStringAppend(d,buf,w);
        pos+=r;
        if (!r && (e->kind != ESCAPE || !w)) break;
    } while (rc==TCL_CONVERT_NOSPACE);
    if (!toUtf && Tcl_GetEncodingNulLength(e) == 2) {
        Tcl_Size length = Tcl_DStringLength(d);
        Tcl_DStringAppend(d, "\0", 1);
        Tcl_DStringSetLength(d, length);
    }
    if (rc != TCL_OK && rc != TCL_ERROR) {
        if (idx) *idx = pos;
        else if (i && (rc == TCL_CONVERT_SYNTAX || rc == TCL_CONVERT_UNKNOWN)) {
            char msg[120], index[32];
            snprintf(index, sizeof(index), "%td", pos);
            if (toUtf) {
                unsigned byte = pos < n ? (unsigned char)s[pos] : 0;
                snprintf(msg, sizeof(msg), "unexpected byte sequence starting at index %s: '\\x%02X'",
                         index, byte);
            } else {
                uint32_t cp = 0;
                if (pos < n) readCodepoint(s + pos, n - pos, f | TCL_ENCODING_END, &cp);
                snprintf(msg, sizeof(msg), "unexpected character at index %s: 'U+%06X'",
                         index, (unsigned)cp);
            }
            error(i, msg);
            Tcl_SetErrorCode(i, "TCL", "ENCODING", "ILLEGALSEQUENCE", index, NULL);
        } else error(i, "encoding conversion failed");
    }
    return rc;
}
int Tcl_ExternalToUtfDStringEx(Tcl_Interp *i,Tcl_Encoding e,const char *s,Tcl_Size n,int f,Tcl_DString *d,Tcl_Size *x) { return dconvert(i,e,s,n,f,d,x,1); }
int Tcl_UtfToExternalDStringEx(Tcl_Interp *i,Tcl_Encoding e,const char *s,Tcl_Size n,int f,Tcl_DString *d,Tcl_Size *x) { return dconvert(i,e,s,n,f,d,x,0); }
char *Tcl_ExternalToUtfDString(Tcl_Encoding e,const char *s,Tcl_Size n,Tcl_DString *d) { dconvert(NULL,e,s,n,TCL_ENCODING_PROFILE_TCL8,d,NULL,1); return Tcl_DStringValue(d); }
char *Tcl_UtfToExternalDString(Tcl_Encoding e,const char *s,Tcl_Size n,Tcl_DString *d) { dconvert(NULL,e,s,n,TCL_ENCODING_PROFILE_TCL8,d,NULL,0); return Tcl_DStringValue(d); }

/* Native command entry point; registered by the runtime's builtin registrar. */
int Xtl_EncodingObjCmd(void *data, Tcl_Interp *ip, int objc, Tcl_Obj *const *objv) {
    static const char *const options[] = {
        "convertfrom", "convertto", "dirs", "names", "profiles", "system", "user"
    };
    int which = -1, matches = 0;
    const char *sub;
    size_t sublen;
    (void)data;
    if (objc < 2) {
        Tcl_WrongNumArgs(ip, 1, objv, "option ?arg ...?");
        return TCL_ERROR;
    }
    sub = Tcl_GetString(objv[1]);
    sublen = strlen(sub);
    for (int i = 0; i < 7; ++i) {
        if (sublen && !strncmp(sub, options[i], sublen)) {
            which = i;
            ++matches;
            if (!strcmp(sub, options[i])) { matches = 1; break; }
        }
    }
    if (matches != 1) {
        error(ip, "bad or ambiguous encoding option");
        return TCL_ERROR;
    }
    if (which == 0 || which == 1) {
        Tcl_Encoding enc;
        Tcl_Obj *failvar = NULL;
        Tcl_DString ds;
        Tcl_Size len, index = -1;
        const char *input;
        int profile = TCL_ENCODING_PROFILE_STRICT, rc;
        if (objc < 3) {
            Tcl_WrongNumArgs(ip, 2, objv, "?-profile profile? ?-failindex var? ?encoding? data");
            return TCL_ERROR;
        }
        if (objc > 3) {
            for (int i = 2; i < objc - 2; i += 2) {
                const char *opt = Tcl_GetString(objv[i]);
                if (i + 1 >= objc - 2) {
                    error(ip, "missing encoding option value");
                    return TCL_ERROR;
                }
                if (!strcmp(opt, "-failindex")) failvar = objv[i+1];
                else if (!strcmp(opt, "-profile")) {
                    const char *p = Tcl_GetString(objv[i+1]);
                    if (!strcmp(p, "strict")) profile = TCL_ENCODING_PROFILE_STRICT;
                    else if (!strcmp(p, "replace")) profile = TCL_ENCODING_PROFILE_REPLACE;
                    else if (!strcmp(p, "tcl8")) profile = TCL_ENCODING_PROFILE_TCL8;
                    else { error(ip, "unknown encoding profile"); return TCL_ERROR; }
                } else { error(ip, "unknown encoding option"); return TCL_ERROR; }
            }
        }
        if (objc == 3) enc = Tcl_GetEncoding(ip, NULL);
        else if (Tcl_GetEncodingFromObj(ip, objv[objc-2], &enc) != TCL_OK) return TCL_ERROR;
        input = which == 0 ? (const char *)Tcl_GetBytesFromObj(ip, objv[objc-1], &len)
                           : Tcl_GetStringFromObj(objv[objc-1], &len);
        if (!input) { Tcl_FreeEncoding(enc); return TCL_ERROR; }
        rc = which == 0
            ? Tcl_ExternalToUtfDStringEx(ip, enc, input, len, profile, &ds, failvar ? &index : NULL)
            : Tcl_UtfToExternalDStringEx(ip, enc, input, len, profile, &ds, failvar ? &index : NULL);
        Tcl_FreeEncoding(enc);
        if (rc == TCL_ERROR || (rc != TCL_OK && !failvar)) {
            Tcl_DStringFree(&ds);
            return TCL_ERROR;
        }
        if (rc == TCL_OK) index = -1;
        if (failvar && !Tcl_ObjSetVar2(ip, failvar, NULL,
                Tcl_NewWideIntObj((Tcl_WideInt)index), TCL_LEAVE_ERR_MSG)) {
            Tcl_DStringFree(&ds);
            return TCL_ERROR;
        }
        Tcl_Obj *result = which == 0
            ? Tcl_NewStringObj(Tcl_DStringValue(&ds), Tcl_DStringLength(&ds))
            : Tcl_NewByteArrayObj((const unsigned char *)Tcl_DStringValue(&ds), Tcl_DStringLength(&ds));
        Tcl_SetObjResult(ip, result);
        Tcl_DStringFree(&ds);
        return TCL_OK;
    }
    if (which == 2) {
        if (objc > 3) {
            Tcl_WrongNumArgs(ip, 2, objv, "?dirList?");
            return TCL_ERROR;
        }
        if (objc == 3 && Tcl_SetEncodingSearchPath(objv[2]) != TCL_OK) {
            Tcl_DString message;
            Tcl_DStringInit(&message);
            Tcl_DStringAppend(&message, "expected directory list but got \"", -1);
            Tcl_DStringAppend(&message, Tcl_GetString(objv[2]), -1);
            Tcl_DStringAppend(&message, "\"", -1);
            error(ip, Tcl_DStringValue(&message));
            Tcl_DStringFree(&message);
            Tcl_SetErrorCode(ip, "TCL", "OPERATION", "ENCODING", "BADPATH", NULL);
            return TCL_ERROR;
        }
        Tcl_Obj *path = objc == 3 ? objv[2] : Tcl_GetEncodingSearchPath();
        if (!path) {
            error(ip, "out of memory");
            return TCL_ERROR;
        }
        Tcl_SetObjResult(ip, path);
        return TCL_OK;
    }
    if ((which == 5 && objc > 3) || (which != 5 && objc != 2)) {
        Tcl_WrongNumArgs(ip, 2, objv, which == 5 ? "?encoding?" : "");
        return TCL_ERROR;
    }
    if (which == 3) Tcl_GetEncodingNames(ip);
    else if (which == 4) Tcl_SetObjResult(ip, Tcl_NewStringObj("replace strict tcl8", -1));
    else {
        if (which == 5 && objc == 3 &&
            Tcl_SetSystemEncoding(ip, Tcl_GetString(objv[2])) != TCL_OK) return TCL_ERROR;
        Tcl_SetObjResult(ip, Tcl_NewStringObj(which == 5 && objc == 3 ? "" :
                                              Tcl_GetEncodingName(NULL), -1));
    }
    return TCL_OK;
}

char *Tcl_TranslateFileName(Tcl_Interp *ip,const char *name,Tcl_DString *buf) {
    const char *slash, *home; struct passwd *pw;
    Tcl_DStringInit(buf);
    if (*name!='~') return (char *)name;
    slash=strchr(name,'/');
    if (!slash) slash=name+strlen(name);
    if (slash==name+1) {
        home=getenv("HOME");
        if (!home || !*home) { error(ip,"couldn't find HOME environment variable to expand path"); return NULL; }
    } else {
        size_t len=(size_t)(slash-name-1);
        char *user=malloc(len+1);
        if (!user) { error(ip,"out of memory"); return NULL; }
        memcpy(user,name+1,len); user[len]=0;
        pw=getpwnam(user); free(user);
        if (!pw) { error(ip,"user doesn't exist"); return NULL; }
        home=pw->pw_dir;
    }
    Tcl_DStringAppend(buf,home,-1); Tcl_DStringAppend(buf,slash,-1);
    return Tcl_DStringValue(buf);
}
