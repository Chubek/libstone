/* util.c -- allocation, diagnostics, and small dynamic arrays. */
#include "aurocks.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) die("out of memory");
    return p;
}

void *xcalloc(size_t n, size_t size) {
    void *p = calloc(n ? n : 1, size ? size : 1);
    if (!p) die("out of memory");
    return p;
}

void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) die("out of memory");
    return q;
}

char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}

void die(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("aurock: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    exit(2);
}

/* ---------------------------------------------------------------- */

void str_init(Str *s) {
    s->data = NULL;
    s->len = s->cap = 0;
}

void str_free(Str *s) {
    free(s->data);
    str_init(s);
}

static void str_grow(Str *s, size_t need) {
    if (need <= s->cap) return;
    size_t cap = s->cap ? s->cap : 32;
    while (cap < need) cap *= 2;
    s->data = xrealloc(s->data, cap);
    s->cap = cap;
}

void str_push(Str *s, char c) {
    str_grow(s, s->len + 1);
    s->data[s->len++] = c;
}

void str_append(Str *s, const char *p, size_t n) {
    str_grow(s, s->len + n);
    memcpy(s->data + s->len, p, n);
    s->len += n;
}

void str_append_cstr(Str *s, const char *p) {
    str_append(s, p, strlen(p));
}

char *str_take(Str *s) {
    str_grow(s, s->len + 1);
    s->data[s->len] = '\0';
    char *p = s->data;
    str_init(s);
    return p;
}

/* ---------------------------------------------------------------- */

void intvec_init(IntVec *v) {
    v->data = NULL;
    v->len = v->cap = 0;
}

void intvec_free(IntVec *v) {
    free(v->data);
    intvec_init(v);
}

static void intvec_grow(IntVec *v, size_t need) {
    if (need <= v->cap) return;
    size_t cap = v->cap ? v->cap : 16;
    while (cap < need) cap *= 2;
    v->data = xrealloc(v->data, cap * sizeof(int));
    v->cap = cap;
}

void intvec_push(IntVec *v, int x) {
    intvec_grow(v, v->len + 1);
    v->data[v->len++] = x;
}

int intvec_contains(const IntVec *v, int x) {
    for (size_t i = 0; i < v->len; ++i)
        if (v->data[i] == x) return 1;
    return 0;
}

static int cmp_int(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

void intvec_sort(IntVec *v) {
    if (v->len > 1) qsort(v->data, v->len, sizeof(int), cmp_int);
}
