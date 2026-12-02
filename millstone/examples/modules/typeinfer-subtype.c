#define MULIB_IMPL_TYPEINFER_CORE
#define MULIB_IMPL_TYPEINFER_SUBTYPE
#include "mulib-typeinfer-subtype.h"
#include <assert.h>

int main(void) {
  mulib_typeinfer_types_t types = {0};
  mulib_typeinfer_type_id_t integer, boolean, first, second, upper, lower;
  const mulib_typeinfer_type_t *node;
  int relation;

  assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_INT, 0, 0, &integer) == MULIB_TYPEINFER_OK);
  assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_BOOL, 0, 0, &boolean) == MULIB_TYPEINFER_OK);
  assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_ARROW, integer, boolean, &first) ==
         MULIB_TYPEINFER_OK);
  assert(mulib_typeinfer_type_make(&types, MULIB_TYPEINFER_ARROW, boolean, integer, &second) ==
         MULIB_TYPEINFER_OK);

  assert(mulib_typeinfer_is_subtype(&types, first, second, NULL, &relation) == MULIB_TYPEINFER_OK);
  assert(relation == 0);
  assert(mulib_typeinfer_join(&types, first, second, NULL, &upper) == MULIB_TYPEINFER_OK);
  assert(mulib_typeinfer_meet(&types, first, second, NULL, &lower) == MULIB_TYPEINFER_OK);

  /* The least upper bound is Bottom -> Top. */
  node = mulib_typeinfer_type_get(&types, upper);
  assert(node && node->kind == MULIB_TYPEINFER_ARROW);
  assert(mulib_typeinfer_type_get(&types, node->a)->kind == MULIB_TYPEINFER_BOTTOM);
  assert(mulib_typeinfer_type_get(&types, node->b)->kind == MULIB_TYPEINFER_TOP);
  assert(mulib_typeinfer_is_subtype(&types, lower, first, NULL, &relation) == MULIB_TYPEINFER_OK);
  assert(relation == 1);
  assert(mulib_typeinfer_is_subtype(&types, second, upper, NULL, &relation) == MULIB_TYPEINFER_OK);
  assert(relation == 1);

  mulib_typeinfer_types_free(&types);
  return 0;
}
