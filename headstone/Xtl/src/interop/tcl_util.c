#include "tcl.h"
#include "internal.h"

#include <stdatomic.h>
#include <stdint.h>

static _Atomic(Tcl_PanicProc *) panic_proc;

const char *Tcl_SetPanicProc(Tcl_PanicProc *proc) {
    atomic_store(&panic_proc, proc);
    return TCL_PATCH_LEVEL;
}

void Tcl_Panic(const char *format, ...) {
    Tcl_PanicProc *proc = atomic_load(&panic_proc);
    va_list args;
    va_start(args, format);
    if (proc) {
        /* Arbitrary C varargs cannot be forwarded to a variadic callback. */
        char message[2048];
        if (vsnprintf(message, sizeof(message), format, args) < 0)
            snprintf(message, sizeof(message), "%s", format);
        proc("%s", message);
    } else {
        vfprintf(stderr, format, args);
        fputc('\n', stderr);
        fflush(stderr);
    }
    va_end(args);
    abort();
}

/* Public Tcl allocations can cross the C API boundary, unlike dt_* storage. */
void *Tcl_AttemptAlloc(size_t size) {
    if (size > PTRDIFF_MAX) return NULL;
    return malloc(size ? size : 1);
}

void *Tcl_AttemptRealloc(void *ptr, size_t size) {
    if (size > PTRDIFF_MAX) return NULL;
    return realloc(ptr, size ? size : 1);
}

void *Tcl_Alloc(size_t size) {
    void *ptr = Tcl_AttemptAlloc(size);
    if (!ptr) Tcl_Panic("unable to allocate %zu bytes", size);
    return ptr;
}

void Tcl_Free(void *ptr) {
    free(ptr);
}

void *Tcl_Realloc(void *ptr, size_t size) {
    void *resized = Tcl_AttemptRealloc(ptr, size);
    if (!resized) Tcl_Panic("unable to reallocate %zu bytes", size);
    return resized;
}

void Tcl_DStringInit(Tcl_DString *dsPtr) {
    dsPtr->string = dsPtr->staticSpace;
    dsPtr->length = 0;
    dsPtr->spaceAvl = sizeof(dsPtr->staticSpace);
    dsPtr->string[0] = '\0';
}

void Tcl_DStringFree(Tcl_DString *dsPtr) {
    if (dsPtr->string != dsPtr->staticSpace) Tcl_Free(dsPtr->string);
    Tcl_DStringInit(dsPtr);
}

static void dstring_reserve(Tcl_DString *dsPtr, size_t length) {
    if (length >= PTRDIFF_MAX) Tcl_Panic("dynamic string too large");
    Tcl_Size needed = (Tcl_Size)length + 1;
    if (needed <= dsPtr->spaceAvl) return;

    Tcl_Size capacity = needed;
    if (dsPtr->spaceAvl <= PTRDIFF_MAX / 2 && capacity < dsPtr->spaceAvl * 2)
        capacity = dsPtr->spaceAvl * 2;
    if (dsPtr->string == dsPtr->staticSpace) {
        dsPtr->string = Tcl_Alloc((size_t)capacity);
        memcpy(dsPtr->string, dsPtr->staticSpace, (size_t)dsPtr->length + 1);
    } else {
        dsPtr->string = Tcl_Realloc(dsPtr->string, (size_t)capacity);
    }
    dsPtr->spaceAvl = capacity;
}

static Tcl_Size dstring_offset(const Tcl_DString *dsPtr, const char *bytes) {
    uintptr_t base = (uintptr_t)dsPtr->string;
    uintptr_t address = (uintptr_t)bytes;
    if (address < base || address - base >= (size_t)dsPtr->spaceAvl) return -1;
    return (Tcl_Size)(address - base);
}

char *Tcl_DStringAppend(Tcl_DString *dsPtr, const char *bytes, Tcl_Size length) {
    size_t count = length < 0 ? strlen(bytes) : (size_t)length;
    if (count == 0) return dsPtr->string;
    if (count >= (size_t)(PTRDIFF_MAX - dsPtr->length))
        Tcl_Panic("dynamic string too large");

    Tcl_Size offset = dstring_offset(dsPtr, bytes);
    dstring_reserve(dsPtr, (size_t)dsPtr->length + count);
    if (offset >= 0) bytes = dsPtr->string + offset;
    memmove(dsPtr->string + dsPtr->length, bytes, count);
    dsPtr->length += (Tcl_Size)count;
    dsPtr->string[dsPtr->length] = '\0';
    return dsPtr->string;
}

static int list_space(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

static int dstring_needs_separator(const char *string, Tcl_Size length) {
    while (length > 0 && string[length - 1] == '{') length--;
    if (length == 0) return 0;
    if (!list_space(string[--length])) return 1;
    int escaped = 0;
    while (length > 0 && string[length - 1] == '\\') {
        escaped = !escaped;
        length--;
    }
    return escaped;
}

char *Tcl_DStringAppendElement(Tcl_DString *dsPtr, const char *element) {
    int separator = dstring_needs_separator(dsPtr->string, dsPtr->length);
    Tcl_Size prefix = dsPtr->length;
    while (prefix > 0 && list_space(dsPtr->string[prefix - 1])) prefix--;
    int flags;
    Tcl_Size bound = Tcl_ScanElement(element, &flags);
    if (separator || dstring_needs_separator(dsPtr->string, prefix))
        flags |= TCL_DONT_QUOTE_HASH;
    if (bound < 0 || bound >= PTRDIFF_MAX - dsPtr->length - separator)
        Tcl_Panic("dynamic string too large");

    Tcl_DString copy;
    Tcl_DStringInit(&copy);
    if (dstring_offset(dsPtr, element) >= 0) {
        /* Conversion is not an in-place operation. */
        element = Tcl_DStringAppend(&copy, element, -1);
    }
    dstring_reserve(dsPtr, (size_t)dsPtr->length + (size_t)separator + (size_t)bound);
    if (separator) dsPtr->string[dsPtr->length++] = ' ';
    dsPtr->length += Tcl_ConvertElement(element, dsPtr->string + dsPtr->length, flags);
    Tcl_DStringFree(&copy);
    return dsPtr->string;
}

void Tcl_DStringStartSublist(Tcl_DString *dsPtr) {
    if (dstring_needs_separator(dsPtr->string, dsPtr->length)) {
        Tcl_DStringAppend(dsPtr, " {", 2);
    } else {
        Tcl_DStringAppend(dsPtr, "{", 1);
    }
}

void Tcl_DStringEndSublist(Tcl_DString *dsPtr) {
    Tcl_DStringAppend(dsPtr, "}", 1);
}

void Tcl_DStringSetLength(Tcl_DString *dsPtr, Tcl_Size length) {
    if (length < 0) length = 0;
    dstring_reserve(dsPtr, (size_t)length);
    dsPtr->length = length;
    dsPtr->string[length] = '\0';
}

Tcl_Obj *Tcl_DStringToObj(Tcl_DString *dsPtr) {
    Tcl_Obj *result = Tcl_NewStringObj(dsPtr->string, dsPtr->length);
    if (!result) Tcl_Panic("unable to convert dynamic string to an object");
    Tcl_DStringFree(dsPtr);
    return result;
}

void Tcl_DStringResult(Tcl_Interp *interp, Tcl_DString *dsPtr) {
    Tcl_SetObjResult(interp, Tcl_DStringToObj(dsPtr));
}

void Tcl_DStringGetResult(Tcl_Interp *interp, Tcl_DString *dsPtr) {
    Tcl_Size length;
    const char *bytes = Tcl_GetStringFromObj(Tcl_GetObjResult(interp), &length);
    Tcl_DStringFree(dsPtr);
    Tcl_DStringAppend(dsPtr, bytes, length);
    Tcl_ResetResult(interp);
}

/* Named entries and anonymous interpreter-deletion registrations share
 * the same lifecycle; only named entries participate in string lookups. */
struct Xtl_TclAssoc {
    struct Xtl_TclAssoc *next;
    Tcl_InterpDeleteProc *proc;
    void *data;
    const char *name;
};

static struct Xtl_TclAssoc **assoc_link(Tcl_Interp *interp, const char *name) {
    struct Xtl_TclAssoc **link = &interp->tclAssocData;
    while (*link) {
        if ((*link)->name && strcmp((*link)->name, name) == 0) break;
        link = &(*link)->next;
    }
    return link;
}

void Tcl_SetAssocData(Tcl_Interp *interp, const char *name,
                      Tcl_InterpDeleteProc *proc, void *clientData) {
    struct Xtl_TclAssoc **link = assoc_link(interp, name);
    if (!*link) {
        size_t length = strlen(name) + 1;
        struct Xtl_TclAssoc *entry = Tcl_Alloc(sizeof(*entry) + length);
        entry->name = memcpy(entry + 1, name, length);
        entry->next = NULL;
        *link = entry;
    }
    (*link)->proc = proc;
    (*link)->data = clientData;
}

void *Tcl_GetAssocData(Tcl_Interp *interp, const char *name,
                       Tcl_InterpDeleteProc **procPtr) {
    struct Xtl_TclAssoc *entry = *assoc_link(interp, name);
    if (!entry) return NULL;
    if (procPtr) *procPtr = entry->proc;
    return entry->data;
}

static void remove_assoc(Tcl_Interp *interp, struct Xtl_TclAssoc **link,
                         int invoke) {
    struct Xtl_TclAssoc *entry = *link;
    *link = entry->next;
    Tcl_InterpDeleteProc *proc = entry->proc;
    void *data = entry->data;
    Tcl_Free(entry);
    if (invoke && proc) proc(data, interp);
}

void Tcl_DeleteAssocData(Tcl_Interp *interp, const char *name) {
    struct Xtl_TclAssoc **link = assoc_link(interp, name);
    if (*link) remove_assoc(interp, link, 1);
}

void Tcl_CallWhenDeleted(Tcl_Interp *interp, Tcl_InterpDeleteProc *proc,
                         void *clientData) {
    struct Xtl_TclAssoc *entry = Tcl_Alloc(sizeof(*entry));
    entry->next = interp->tclAssocData;
    entry->proc = proc;
    entry->data = clientData;
    entry->name = NULL;
    interp->tclAssocData = entry;
}

void Tcl_DontCallWhenDeleted(Tcl_Interp *interp, Tcl_InterpDeleteProc *proc,
                             void *clientData) {
    struct Xtl_TclAssoc **link = &interp->tclAssocData;
    while (*link) {
        struct Xtl_TclAssoc *entry = *link;
        if (!entry->name && entry->proc == proc && entry->data == clientData) {
            remove_assoc(interp, link, 0);
            return;
        }
        link = &entry->next;
    }
}

void Xtl_TclDeleteAssocData(Xtl_Interp *interp) {
    while (interp->tclAssocData) remove_assoc(interp, &interp->tclAssocData, 1);
}
