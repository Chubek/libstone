#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

#define MULIB_IMPL_TYPEINFER_CORE
#include "mulib-typeinfer-core.h"

static int fail_memo_allocation;

static void *test_calloc(size_t count, size_t size) {
  return fail_memo_allocation ? NULL : calloc(count, size);
}

#define calloc test_calloc
#define MULIB_IMPL_TYPEINFER_SUBTYPE
#include "mulib-typeinfer-subtype.h"
#undef calloc

static mulib_typeinfer_type_id_t make(mulib_typeinfer_types_t *types, mulib_typeinfer_type_kind_t kind,
                                     size_t a, size_t b) {
  mulib_typeinfer_type_id_t id = 0;
  assert(mulib_typeinfer_type_make(types, kind, a, b, &id) == MULIB_TYPEINFER_OK);
  return id;
}

static int is_subtype(const mulib_typeinfer_types_t *types, mulib_typeinfer_type_id_t a,
                      mulib_typeinfer_type_id_t b) {
  int relation = -1;
  assert(mulib_typeinfer_is_subtype(types, a, b, NULL, &relation) == MULIB_TYPEINFER_OK);
  assert(relation == 0 || relation == 1);
  return relation;
}

static void check_bounds(mulib_typeinfer_types_t *types, mulib_typeinfer_type_id_t a,
                         mulib_typeinfer_type_id_t b, mulib_typeinfer_type_id_t join,
                         mulib_typeinfer_type_id_t meet) {
  size_t count = types->count;
  mulib_typeinfer_type_id_t result;
  assert(mulib_typeinfer_join(types, a, b, NULL, &result) == MULIB_TYPEINFER_OK && result == join);
  assert(mulib_typeinfer_join(types, b, a, NULL, &result) == MULIB_TYPEINFER_OK && result == join);
  assert(mulib_typeinfer_meet(types, a, b, NULL, &result) == MULIB_TYPEINFER_OK && result == meet);
  assert(mulib_typeinfer_meet(types, b, a, NULL, &result) == MULIB_TYPEINFER_OK && result == meet);
  assert(types->count == count);
  assert(is_subtype(types, a, join) && is_subtype(types, b, join));
  assert(is_subtype(types, meet, a) && is_subtype(types, meet, b));
}

static void lattice(void) {
  mulib_typeinfer_types_t types = {0};
  size_t integer = make(&types, MULIB_TYPEINFER_INT, 0, 0);
  size_t boolean = make(&types, MULIB_TYPEINFER_BOOL, 0, 0);
  size_t unit = make(&types, MULIB_TYPEINFER_UNIT, 0, 0);
  size_t top = make(&types, MULIB_TYPEINFER_TOP, 0, 0);
  size_t bottom = make(&types, MULIB_TYPEINFER_BOTTOM, 0, 0);
  size_t v0 = make(&types, MULIB_TYPEINFER_VAR, 0, 0);
  size_t v1 = make(&types, MULIB_TYPEINFER_VAR, SIZE_MAX, 0);
  size_t narrow = make(&types, MULIB_TYPEINFER_ARROW, top, integer);
  size_t wide = make(&types, MULIB_TYPEINFER_ARROW, integer, top);
  size_t left = make(&types, MULIB_TYPEINFER_PRODUCT, boolean, top);
  size_t right = make(&types, MULIB_TYPEINFER_PRODUCT, integer, boolean);
  size_t prod_join = make(&types, MULIB_TYPEINFER_PRODUCT, top, top);
  size_t prod_meet = make(&types, MULIB_TYPEINFER_PRODUCT, bottom, boolean);
  size_t left_arrow = make(&types, MULIB_TYPEINFER_ARROW, left, left);
  size_t right_arrow = make(&types, MULIB_TYPEINFER_ARROW, right, right);
  size_t arrow_join = make(&types, MULIB_TYPEINFER_ARROW, prod_meet, prod_join);
  size_t arrow_meet = make(&types, MULIB_TYPEINFER_ARROW, prod_join, prod_meet);

  assert(v0 == make(&types, MULIB_TYPEINFER_VAR, 0, 0));
  assert(is_subtype(&types, v0, v0));
  assert(is_subtype(&types, bottom, v0) && is_subtype(&types, v1, top));
  assert(!is_subtype(&types, top, v0) && !is_subtype(&types, v1, bottom));
  assert(!is_subtype(&types, v0, v1) && !is_subtype(&types, v0, integer));
  assert(!is_subtype(&types, integer, boolean) && !is_subtype(&types, boolean, unit));
  assert(is_subtype(&types, narrow, wide) && !is_subtype(&types, wide, narrow));
  assert(is_subtype(&types, left, prod_join) && is_subtype(&types, prod_meet, right));
  assert(!is_subtype(&types, left, right) && !is_subtype(&types, right, left));

  check_bounds(&types, v0, v0, v0, v0);
  check_bounds(&types, v0, v1, top, bottom);
  check_bounds(&types, v0, bottom, v0, bottom);
  check_bounds(&types, v0, top, top, v0);
  check_bounds(&types, narrow, left, top, bottom);
  check_bounds(&types, narrow, wide, wide, narrow);
  check_bounds(&types, left, right, prod_join, prod_meet);
  check_bounds(&types, left_arrow, right_arrow, arrow_join, arrow_meet);
  mulib_typeinfer_types_free(&types);
}

static void failures(void) {
  mulib_typeinfer_types_t types = {0};
  mulib_typeinfer_subtype_limits_t limits = {0, 0};
  mulib_typeinfer_type_id_t result = SIZE_MAX;
  int relation = -1;
  assert(mulib_typeinfer_is_subtype(&types, 1, 1, NULL, &relation) == MULIB_TYPEINFER_INVALID);
  assert(mulib_typeinfer_join(NULL, 1, 1, NULL, &result) == MULIB_TYPEINFER_INVALID);
  assert(result == SIZE_MAX && relation == -1 && types.count == 0);

  size_t integer = make(&types, MULIB_TYPEINFER_INT, 0, 0);
  size_t boolean = make(&types, MULIB_TYPEINFER_BOOL, 0, 0);
  size_t pair_int = make(&types, MULIB_TYPEINFER_PRODUCT, integer, integer);
  size_t pair_bool = make(&types, MULIB_TYPEINFER_PRODUCT, boolean, boolean);
  size_t left = make(&types, MULIB_TYPEINFER_PRODUCT, integer, pair_int);
  size_t right = make(&types, MULIB_TYPEINFER_PRODUCT, boolean, pair_bool);
  size_t count = types.count;
  assert(mulib_typeinfer_is_subtype(&types, 0, left, NULL, &relation) == MULIB_TYPEINFER_INVALID);
  assert(mulib_typeinfer_is_subtype(&types, left, right, NULL, NULL) == MULIB_TYPEINFER_INVALID);
  assert(mulib_typeinfer_meet(&types, left, count + 1, NULL, &result) == MULIB_TYPEINFER_INVALID);
  assert(mulib_typeinfer_join(&types, left, right, NULL, NULL) == MULIB_TYPEINFER_INVALID);
  assert(result == SIZE_MAX && relation == -1 && types.count == count);

  /* The first child interns a type before the second child hits the depth or work limit. */
  limits.max_depth = 2;
  assert(mulib_typeinfer_join(&types, left, right, &limits, &result) == MULIB_TYPEINFER_LIMIT);
  assert(result == SIZE_MAX && types.count == count);
  limits.max_depth = 0;
  limits.max_work = count + 3;
  assert(mulib_typeinfer_meet(&types, left, right, &limits, &result) == MULIB_TYPEINFER_LIMIT);
  assert(result == SIZE_MAX && types.count == count);
  limits.max_work = 1;
  assert(mulib_typeinfer_is_subtype(&types, pair_int, pair_bool, &limits, &relation) == MULIB_TYPEINFER_LIMIT);
  assert(relation == -1);

  fail_memo_allocation = 1;
  assert(mulib_typeinfer_join(&types, pair_int, pair_bool, NULL, &result) == MULIB_TYPEINFER_OOM);
  assert(mulib_typeinfer_is_subtype(&types, pair_int, pair_bool, NULL, &relation) == MULIB_TYPEINFER_OOM);
  fail_memo_allocation = 0;
  assert(result == SIZE_MAX && relation == -1 && types.count == count);
  assert(!mulib_typeinfer_type_get(&types, count + 1));
  assert(mulib_typeinfer_type_get(&types, left)->b == pair_int);

  assert(mulib_typeinfer_join(&types, pair_int, pair_bool, NULL, &result) == MULIB_TYPEINFER_OK);
  assert(result == count + 2 && types.count == count + 2);
  assert(mulib_typeinfer_type_get(&types, count + 1)->kind == MULIB_TYPEINFER_TOP);
  mulib_typeinfer_types_free(&types);
}

static void shared_dags(void) {
  mulib_typeinfer_types_t types = {0};
  mulib_typeinfer_subtype_limits_t limits = {8192, 0};
  int relation = -1;
  mulib_typeinfer_type_id_t result;
  size_t integer = make(&types, MULIB_TYPEINFER_INT, 0, 0);
  size_t boolean = make(&types, MULIB_TYPEINFER_BOOL, 0, 0);
  size_t top = make(&types, MULIB_TYPEINFER_TOP, 0, 0);
  size_t left = integer, middle = boolean, right = top;
  for (size_t i = 0; i < 32; ++i) {
    left = make(&types, MULIB_TYPEINFER_PRODUCT, left, left);
    middle = make(&types, MULIB_TYPEINFER_PRODUCT, middle, middle);
    right = make(&types, MULIB_TYPEINFER_PRODUCT, right, right);
  }
  assert(mulib_typeinfer_is_subtype(&types, left, right, &limits, &relation) == MULIB_TYPEINFER_OK);
  assert(relation == 1);
  assert(mulib_typeinfer_join(&types, left, middle, &limits, &result) == MULIB_TYPEINFER_OK);
  assert(result == right);
  for (size_t i = 32; i < 256; ++i) {
    left = make(&types, MULIB_TYPEINFER_PRODUCT, left, left);
    right = make(&types, MULIB_TYPEINFER_PRODUCT, right, right);
  }
  limits.max_depth = SIZE_MAX;
  relation = -1;
  assert(mulib_typeinfer_is_subtype(&types, left, right, &limits, &relation) == MULIB_TYPEINFER_LIMIT);
  assert(relation == -1);
  mulib_typeinfer_types_free(&types);
}

static void memo_depth(void) {
  mulib_typeinfer_types_t types = {0};
  mulib_typeinfer_subtype_limits_t limits = {0, 3};
  int relation = -1;
  size_t integer = make(&types, MULIB_TYPEINFER_INT, 0, 0);
  size_t top = make(&types, MULIB_TYPEINFER_TOP, 0, 0);
  size_t a = make(&types, MULIB_TYPEINFER_PRODUCT, integer, integer);
  size_t b = make(&types, MULIB_TYPEINFER_PRODUCT, top, top);
  size_t inner_a = make(&types, MULIB_TYPEINFER_PRODUCT, a, integer);
  size_t inner_b = make(&types, MULIB_TYPEINFER_PRODUCT, b, integer);
  size_t left = make(&types, MULIB_TYPEINFER_PRODUCT, a, inner_a);
  size_t right = make(&types, MULIB_TYPEINFER_PRODUCT, b, inner_b);

  /* The first branch memoizes (a, b); the longer second branch cannot reuse it at depth 3. */
  assert(mulib_typeinfer_is_subtype(&types, left, right, &limits, &relation) == MULIB_TYPEINFER_LIMIT);
  assert(relation == -1);
  limits.max_depth = 4;
  assert(mulib_typeinfer_is_subtype(&types, left, right, &limits, &relation) == MULIB_TYPEINFER_OK);
  assert(relation == 1);
  mulib_typeinfer_types_free(&types);
}

int main(void) {
  lattice();
  failures();
  shared_dags();
  memo_depth();
  return 0;
}
