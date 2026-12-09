#include "sysml.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <stdalign.h>

struct ArenaBlock { struct ArenaBlock *next; size_t used, capacity; max_align_t data[]; };
static void oom(void) { fputs("sysml: allocation failure\n", stderr); exit(EXIT_FAILURE); }
void *xmalloc(size_t n) { void *p = malloc(n ? n : 1); if (!p) oom(); return p; }
void *xrealloc(void *p, size_t n) { p = realloc(p, n ? n : 1); if (!p) oom(); return p; }
void *arena_alloc(Arena *a, size_t n) {
    size_t align = alignof(max_align_t);
    if (n > SIZE_MAX - align) oom();
    n = (n + align - 1) / align * align;
    if (!n) n = align;
    ArenaBlock *b = a->head;
    if (!b || n > b->capacity - b->used) {
        size_t cap = n > 4096 ? n : 4096;
        if (cap > SIZE_MAX - sizeof(*b)) oom();
        b = xmalloc(sizeof(*b) + cap);
        b->next = a->head; b->used = 0; b->capacity = cap; a->head = b;
    }
    void *p = (unsigned char *)b->data + b->used;
    b->used += n; memset(p, 0, n); return p;
}
char *arena_strndup(Arena *a, const char *s, size_t n) {
    if (n == SIZE_MAX) oom();
    char *p = arena_alloc(a, n + 1); memcpy(p, s, n); p[n] = 0; return p;
}
void arena_reset(Arena *a) {
    ArenaBlock *b = a->head;
    while (b) { ArenaBlock *next = b->next; free(b); b = next; }
    a->head = NULL;
}
void arena_free(Arena *a) { arena_reset(a); }
void diagnostics_init(Diagnostics *d, Arena *a) { *d = (Diagnostics){0}; d->arena = a; }
void diagnostic_add(Diagnostics *d, Span s, const char *fmt, ...) {
    va_list ap, copy; va_start(ap, fmt); va_copy(copy, ap);
    int n = vsnprintf(NULL, 0, fmt, copy); va_end(copy);
    if (n < 0) { va_end(ap); return; }
    char *message = arena_alloc(d->arena, (size_t)n + 1);
    vsnprintf(message, (size_t)n + 1, fmt, ap); va_end(ap);
    Diagnostic *item = arena_alloc(d->arena, sizeof(*item));
    item->span = s; item->message = message;
    if (d->tail) d->tail->next = item; else d->head = item;
    d->tail = item; ++d->count;
}
void diagnostics_print(const Diagnostics *d, FILE *out, const char *file) {
    for (const Diagnostic *it = d->head; it; it = it->next)
        fprintf(out, "%s:%u:%u: %s\n", file ? file : "<source>",
                it->span.line, it->span.column, it->message);
}
