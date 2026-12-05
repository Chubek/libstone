#define MULIB_IMPL_TYPEINFER
#define MULIB_IMPL_TYPEINFER_CORE
#define MULIB_IMPL_TYPEINFER_BIDIRECTIONAL
#define MULIB_IMPL_TYPEINFER_HM
#define MULIB_IMPL_TYPEINFER_INHABIT
#define MULIB_IMPL_TYPEINFER_UNIFY
#include "mulib-typeinfer.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static mulib_typeinfer_type_id_t intern(mulib_typeinfer_types_t *types,
    mulib_typeinfer_type_kind_t kind, size_t a, size_t b)
{
    mulib_typeinfer_type_id_t id = 0;
    assert(mulib_typeinfer_type_make(types, kind, a, b, &id) == MULIB_TYPEINFER_OK);
    return id;
}

int main(void)
{
    mulib_typeinfer_types_t types = {0};
    const mulib_typeinfer_type_id_t a = intern(&types, MULIB_TYPEINFER_VAR, 0, 0);
    const mulib_typeinfer_type_id_t b = intern(&types, MULIB_TYPEINFER_VAR, 1, 0);
    const mulib_typeinfer_type_id_t ab = intern(&types, MULIB_TYPEINFER_PRODUCT, a, b);
    const mulib_typeinfer_type_id_t goal = intern(&types, MULIB_TYPEINFER_ARROW, ab, a);
    mulib_typeinfer_type_id_t result = 0;
    mulib_typeinfer_expr_t *term = NULL;
    size_t count = 0;

    assert(mulib_typeinfer_inhabit(&types, goal, NULL, 0, 32, 4096, &term, &count) ==
           MULIB_TYPEINFER_OK);
    assert(mulib_typeinfer_bidirectional_synth(&types, term, count, count,
                                             NULL, 0, &result) == MULIB_TYPEINFER_OK);
    assert(result == goal);
    assert(mulib_typeinfer_hm_infer(&types, term, count, count, NULL, &result) ==
           MULIB_TYPEINFER_OK);
    assert(result == goal);

    const mulib_typeinfer_type_id_t boolean = intern(&types, MULIB_TYPEINFER_BOOL, 0, 0);
    const mulib_typeinfer_type_id_t integer = intern(&types, MULIB_TYPEINFER_INT, 0, 0);
    const mulib_typeinfer_equation_t equations[] = {{a, integer}, {b, boolean}};
    assert(mulib_typeinfer_solve(&types, equations, 2, &goal, 1, &result) ==
           MULIB_TYPEINFER_OK);
    const mulib_typeinfer_type_t specialized = *mulib_typeinfer_type_get(&types, result);
    const mulib_typeinfer_type_t parameter =
        *mulib_typeinfer_type_get(&types, specialized.a);
    assert(specialized.kind == MULIB_TYPEINFER_ARROW && specialized.b == integer);
    assert(parameter.kind == MULIB_TYPEINFER_PRODUCT &&
           parameter.a == integer && parameter.b == boolean);
    assert(strcmp(mulib_typeinfer_status_string(MULIB_TYPEINFER_OCCURS), "infinite type") == 0);
    free(term);
    mulib_typeinfer_types_free(&types);
    return 0;
}
