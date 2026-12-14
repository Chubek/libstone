/* test_xtlmt.c -- MemTKX integration tests for Xtl.
 *
 * Verifies:
 *  1. The MemTKX heap is active (nonzero arena).
 *  2. Tcl value alloc/free flows through the MemTKX arena
 *     (live allocation count returns to baseline after DecrRefCount).
 *  3. XtlMT malloc/realloc/strdup preserve contents.
 *  4. The MarkSweep GC hook allocates, marks, and sweeps.
 *  5. Script evaluation still works end to end.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xtl.h"
#include "../src/runtime/xtlmt_heap.h"

static int checks = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

/* XTL_MT_DISABLE=1 bypasses the arena (libc fallback); assertions
 * about arena usage are then relaxed, lifetime accounting still holds. */
static int xtlmt_disabled(void) {
    const char *v = getenv("XTL_MT_DISABLE");
    return v && (*v == '1' || *v == 'y' || *v == 'Y');
}

static int test_heap_active(void) {
    size_t used = 0, size = 0, live = 0;
    Xtl_MemStats(&used, &size, &live);
    if (xtlmt_disabled()) {
        CHECK(size == 0);
        printf("ok heap bypassed (XTL_MT_DISABLE=1)\n");
        return 0;
    }
    CHECK(size > 0); /* zero arena would mean the bridge failed to init */
    printf("ok heap active (arena %zu bytes)\n", size);
    return 0;
}

static int test_value_flow(void) {
    size_t used0 = 0, live0 = 0;
    Xtl_MemStats(&used0, NULL, &live0);

    Xtl_Obj *o = Xtl_NewStringObj("hello memtkx", -1);
    CHECK(o != NULL);
    size_t used1 = 0, live1 = 0;
    Xtl_MemStats(&used1, NULL, &live1);
    CHECK(live1 == live0 + 2); /* struct + string bytes, both tracked */
    if (!xtlmt_disabled()) CHECK(used1 > used0);

    Xtl_Obj *d = Xtl_DuplicateObj(o);
    CHECK(d != NULL);
    CHECK(strcmp(Xtl_GetString(d), "hello memtkx") == 0);
    Xtl_IncrRefCount(d);
    Xtl_DecrRefCount(d);
    Xtl_DecrRefCount(d);
    Xtl_DecrRefCount(o);

    size_t used2 = 0, live2 = 0;
    Xtl_MemStats(&used2, NULL, &live2);
    CHECK(live2 == live0);
    CHECK(used2 == used0);
    printf("ok value alloc/free flows through MemTKX\n");
    return 0;
}

static int test_mem_primitives(void) {
    char *s = XtlMT_StrDup("abc");
    CHECK(s != NULL && strcmp(s, "abc") == 0);
    char *g = XtlMT_Realloc(s, 16);
    CHECK(g != NULL && strcmp(g, "abc") == 0);
    memcpy(g + 3, "defghij", 8);
    char *h = XtlMT_Realloc(g, 4);
    CHECK(h != NULL && memcmp(h, "abcd", 4) == 0);
    XtlMT_Free(h);
    XtlMT_Free(NULL); /* no-op */
    void *z = XtlMT_Calloc(4, 8);
    CHECK(z != NULL);
    for (int i = 0; i < 32; i++) CHECK(((char *)z)[i] == 0);
    XtlMT_Free(z);
    printf("ok XtlMT primitives preserve contents\n");
    return 0;
}

static int test_gc_hook(void) {
    void *a = NULL, *b = NULL;
    CHECK(XtlMT_GcAlloc(64, 8, &a) == 0);
    CHECK(XtlMT_GcAlloc(128, 8, &b) == 0);
    CHECK(a != NULL && b != NULL && a != b);
    CHECK(XtlMT_GcMark(a) == 0);
    CHECK(XtlMT_GcMark(a) == 0); /* idempotent */
    size_t freed = 0, freedBytes = 0;
    CHECK(XtlMT_GcCollect(&freed, &freedBytes) == 0);
    CHECK(freed == 1); /* b was unrooted: swept */
    CHECK(freedBytes == 128);
    /* Public API wraps the same collection; unroot a so it sweeps. */
    CHECK(XtlMT_GcUnmark(a) == 0);
    CHECK(XtlMT_GcUnmark(a) == -1); /* already unrooted */
    freed = 0;
    CHECK(Xtl_GcCollect(&freed, NULL) == 0);
    CHECK(freed == 1);
    CHECK(Xtl_GcCollect(&freed, NULL) == 0);
    CHECK(freed == 0);
    CHECK(XtlMT_GcMark((void *)0x1) == -1); /* unknown address */
    printf("ok MarkSweep GC hook marks and sweeps\n");
    return 0;
}

static int test_eval(void) {
    Xtl_Interp *ip = Xtl_CreateInterp();
    CHECK(ip != NULL);
    CHECK(Xtl_Eval(ip, "set x 1; set x") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(ip), "1") == 0);
    CHECK(Xtl_Eval(ip, "set l [list a b c]; llength $l") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(ip), "3") == 0);
    CHECK(Xtl_Eval(ip, "expr 2+3*4") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(ip), "14") == 0);
    CHECK(Xtl_Eval(ip, "proc add {a b} {expr $a+$b}; add 3 4") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(ip), "7") == 0);
    Xtl_DeleteInterp(ip);
    printf("ok script evaluation unaffected\n");
    return 0;
}

int main(void) {
    if (test_heap_active()) return 1;
    if (test_value_flow()) return 1;
    if (test_mem_primitives()) return 1;
    if (test_gc_hook()) return 1;
    if (test_eval()) return 1;
    printf("PASS all %d checks (test_xtlmt)\n", checks);
    return 0;
}
