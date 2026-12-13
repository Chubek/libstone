/* Standalone API contract test for mulib-pdfoptimize. */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFOPTIMIZE
#include "mulib-pdfoptimize.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    mulib_pdfoptimize_edge_t edges[] = {{1, 2}, {2, 3}, {4, 5}};
    unsigned char reachable[6] = {0};
    size_t relocate[6] = {0}, kept = 0;
    size_t sizes[6] = {0, 10, 20, 30, 40, 50};
    size_t kept_bytes = 0, dropped_bytes = 0;

    assert(mulib_pdfoptimize_reachable(5, edges, 3, 1, reachable,
                                       sizeof reachable));
    assert(reachable[0] == 0 && reachable[1] && reachable[2] && reachable[3]
           && !reachable[4] && !reachable[5]);
    assert(mulib_pdfoptimize_relocate(5, reachable, relocate, 6, &kept));
    assert(kept == 3 && relocate[0] == 0 && relocate[1] == 1
           && relocate[2] == 2 && relocate[3] == 3 && relocate[4] == 0
           && relocate[5] == 0);
    assert(mulib_pdfoptimize_savings(5, sizes, reachable, &kept_bytes,
                                     &dropped_bytes));
    assert(kept_bytes == 60 && dropped_bytes == 90);

    assert(!mulib_pdfoptimize_reachable(5, edges, 3, 0, reachable,
                                        sizeof reachable));
    assert(!mulib_pdfoptimize_reachable(5, edges, 3, 6, reachable,
                                        sizeof reachable));
    assert(!mulib_pdfoptimize_reachable(5, edges, 3, 1, reachable, 5));
    mulib_pdfoptimize_edge_t bad = {1, 6};
    assert(!mulib_pdfoptimize_reachable(5, &bad, 1, 1, reachable,
                                        sizeof reachable));
    assert(!mulib_pdfoptimize_relocate(5, reachable, relocate, 5, &kept));
    sizes[1] = SIZE_MAX;
    sizes[2] = 1;
    assert(!mulib_pdfoptimize_savings(5, sizes, reachable, &kept_bytes,
                                      &dropped_bytes));
    return 0;
}
