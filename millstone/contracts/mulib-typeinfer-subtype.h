/** @file mulib-typeinfer-subtype.h
 * @brief Bounded structural subtyping and lattice bounds over the shared type arena.
 * Define MULIB_IMPL_TYPEINFER_SUBTYPE in one translation unit, and provide
 * the implementation of mulib-typeinfer-core.h.
 */
#ifndef MULIB_TYPEINFER_SUBTYPE_H
#define MULIB_TYPEINFER_SUBTYPE_H

#include "mulib-typeinfer-core.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Zero fields select 65536 work units and 256 levels (the depth ceiling).
 * The root is at level one. Work counts pair visits, memo table probes, and
 * an upper bound on the work to intern a result node. */
typedef struct mulib_typeinfer_subtype_limits {
  size_t max_work;
  size_t max_depth;
} mulib_typeinfer_subtype_limits_t;

/** Decide whether sub <: super. On OK, write 1 for true or 0 for false.
 * NULL limits select defaults. Errors leave the output unchanged. */
mulib_typeinfer_status_t mulib_typeinfer_is_subtype(
    const mulib_typeinfer_types_t *types, mulib_typeinfer_type_id_t sub,
    mulib_typeinfer_type_id_t super, const mulib_typeinfer_subtype_limits_t *limits,
    int *out);

/** Intern the least upper bound of a and b. NULL limits select defaults.
 * Errors leave the output and arena count unchanged. The output must not
 * alias arena storage; even failure may invalidate borrowed node pointers. */
mulib_typeinfer_status_t mulib_typeinfer_join(
    mulib_typeinfer_types_t *types, mulib_typeinfer_type_id_t a,
    mulib_typeinfer_type_id_t b, const mulib_typeinfer_subtype_limits_t *limits,
    mulib_typeinfer_type_id_t *out);

/** Intern the greatest lower bound of a and b. NULL limits select defaults.
 * Errors leave the output and arena count unchanged. The output must not
 * alias arena storage; even failure may invalidate borrowed node pointers. */
mulib_typeinfer_status_t mulib_typeinfer_meet(
    mulib_typeinfer_types_t *types, mulib_typeinfer_type_id_t a,
    mulib_typeinfer_type_id_t b, const mulib_typeinfer_subtype_limits_t *limits,
    mulib_typeinfer_type_id_t *out);

#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_TYPEINFER_SUBTYPE) && !defined(MULIB_TYPEINFER_SUBTYPE_IMPLEMENTED)
#define MULIB_TYPEINFER_SUBTYPE_IMPLEMENTED

#include <stdint.h>
#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum mulib_typeinfer_subtype_op_ {
  MULIB_TYPEINFER_SUBTYPE_CHECK_,
  MULIB_TYPEINFER_SUBTYPE_JOIN_,
  MULIB_TYPEINFER_SUBTYPE_MEET_
} mulib_typeinfer_subtype_op_;

typedef struct mulib_typeinfer_subtype_result_ {
  size_t value; /* Boolean for a check, canonical type ID for a bound. */
  size_t height;
} mulib_typeinfer_subtype_result_;

typedef struct mulib_typeinfer_subtype_entry_ {
  mulib_typeinfer_type_id_t left, right;
  mulib_typeinfer_subtype_op_ op;
  mulib_typeinfer_subtype_result_ result;
} mulib_typeinfer_subtype_entry_;

typedef struct mulib_typeinfer_subtype_walk_ {
  const mulib_typeinfer_types_t *types;
  mulib_typeinfer_types_t *writable;
  mulib_typeinfer_subtype_entry_ *memo;
  size_t capacity, count, work;
} mulib_typeinfer_subtype_walk_;

static mulib_typeinfer_subtype_entry_ *mulib_typeinfer_subtype_slot_(
    mulib_typeinfer_subtype_walk_ *walk, mulib_typeinfer_subtype_entry_ *table,
    size_t capacity, mulib_typeinfer_type_id_t left, mulib_typeinfer_type_id_t right,
    mulib_typeinfer_subtype_op_ op) {
  uint64_t hash = (uint64_t)left * UINT64_C(0x9e3779b97f4a7c15);
  size_t index;
  hash ^= (uint64_t)right * UINT64_C(0xbf58476d1ce4e5b9)
       + (uint64_t)op * UINT64_C(0x94d049bb133111eb);
  hash ^= hash >> 32;
  index = (size_t)hash & (capacity - 1);
  while (walk->work) {
    mulib_typeinfer_subtype_entry_ *entry = &table[index];
    --walk->work;
    if (!entry->left || (entry->left == left && entry->right == right && entry->op == op))
      return entry;
    index = (index + 1) & (capacity - 1);
  }
  return NULL;
}

static mulib_typeinfer_status_t mulib_typeinfer_subtype_grow_(
    mulib_typeinfer_subtype_walk_ *walk) {
  mulib_typeinfer_subtype_entry_ *table;
  size_t i, capacity = walk->capacity ? walk->capacity : 8;
  if (capacity > SIZE_MAX / 2 / sizeof *table)
    return MULIB_TYPEINFER_LIMIT;
  capacity *= 2;
  table = (mulib_typeinfer_subtype_entry_ *)calloc(capacity, sizeof *table);
  if (!table)
    return MULIB_TYPEINFER_OOM;
  for (i = 0; i < walk->capacity; ++i) {
    mulib_typeinfer_subtype_entry_ *old = &walk->memo[i];
    mulib_typeinfer_subtype_entry_ *slot;
    if (!old->left)
      continue;
    slot = mulib_typeinfer_subtype_slot_(walk, table, capacity, old->left, old->right, old->op);
    if (!slot) {
      free(table);
      return MULIB_TYPEINFER_LIMIT;
    }
    *slot = *old;
  }
  free(walk->memo);
  walk->memo = table;
  walk->capacity = capacity;
  return MULIB_TYPEINFER_OK;
}

static mulib_typeinfer_status_t mulib_typeinfer_subtype_make_(
    mulib_typeinfer_subtype_walk_ *walk, mulib_typeinfer_type_kind_t kind,
    size_t a, size_t b, mulib_typeinfer_type_id_t *out) {
  /* Charge for the request and a full scan of the current intern table. */
  if (walk->writable->count >= walk->work)
    return MULIB_TYPEINFER_LIMIT;
  walk->work -= walk->writable->count + 1;
  return mulib_typeinfer_type_make(walk->writable, kind, a, b, out);
}

static mulib_typeinfer_status_t mulib_typeinfer_subtype_visit_(
    mulib_typeinfer_subtype_walk_ *walk, mulib_typeinfer_type_id_t left_id,
    mulib_typeinfer_type_id_t right_id, mulib_typeinfer_subtype_op_ op,
    size_t depth_left, mulib_typeinfer_subtype_result_ *out) {
  const mulib_typeinfer_type_t *left, *right;
  mulib_typeinfer_type_kind_t kind, extreme = MULIB_TYPEINFER_TOP;
  mulib_typeinfer_subtype_op_ first_op = op;
  mulib_typeinfer_type_id_t first_left, first_right, second_left, second_right;
  mulib_typeinfer_subtype_result_ first, second;
  mulib_typeinfer_subtype_entry_ *slot;
  mulib_typeinfer_status_t status;

  if (!depth_left || !walk->work)
    return MULIB_TYPEINFER_LIMIT;
  --walk->work;
  left = mulib_typeinfer_type_get(walk->types, left_id);
  right = mulib_typeinfer_type_get(walk->types, right_id);
  if (!left || !right)
    return MULIB_TYPEINFER_INVALID;

  out->height = 1;
  if (left_id == right_id) {
    out->value = op == MULIB_TYPEINFER_SUBTYPE_CHECK_ ? 1 : left_id;
    return MULIB_TYPEINFER_OK;
  }
  if (op == MULIB_TYPEINFER_SUBTYPE_CHECK_) {
    if (left->kind == MULIB_TYPEINFER_BOTTOM || right->kind == MULIB_TYPEINFER_TOP) {
      out->value = 1;
      return MULIB_TYPEINFER_OK;
    }
  } else {
    mulib_typeinfer_type_kind_t neutral = MULIB_TYPEINFER_BOTTOM;
    if (op == MULIB_TYPEINFER_SUBTYPE_MEET_) {
      extreme = MULIB_TYPEINFER_BOTTOM;
      neutral = MULIB_TYPEINFER_TOP;
    }
    if (left->kind == extreme || right->kind == neutral) {
      out->value = left_id;
      return MULIB_TYPEINFER_OK;
    }
    if (right->kind == extreme || left->kind == neutral) {
      out->value = right_id;
      return MULIB_TYPEINFER_OK;
    }
  }

  kind = left->kind;
  if (kind != right->kind || (kind != MULIB_TYPEINFER_ARROW && kind != MULIB_TYPEINFER_PRODUCT)) {
    if (op == MULIB_TYPEINFER_SUBTYPE_CHECK_) {
      out->value = 0;
      return MULIB_TYPEINFER_OK;
    }
    return mulib_typeinfer_subtype_make_(walk, extreme, 0, 0, &out->value);
  }

  if (walk->capacity) {
    slot = mulib_typeinfer_subtype_slot_(walk, walk->memo, walk->capacity, left_id, right_id, op);
    if (!slot)
      return MULIB_TYPEINFER_LIMIT;
    if (slot->left) {
      /* A result reached by a shorter path cannot bypass the depth bound. */
      if (slot->result.height > depth_left)
        return MULIB_TYPEINFER_LIMIT;
      *out = slot->result;
      return MULIB_TYPEINFER_OK;
    }
  }

  /* Interning a bound below may move the arena, so keep only IDs here. */
  first_left = left->a;
  first_right = right->a;
  second_left = left->b;
  second_right = right->b;
  if (kind == MULIB_TYPEINFER_ARROW) {
    switch (op) {
    case MULIB_TYPEINFER_SUBTYPE_CHECK_:
      first_left = right->a;
      first_right = left->a;
      break;
    case MULIB_TYPEINFER_SUBTYPE_JOIN_:
      first_op = MULIB_TYPEINFER_SUBTYPE_MEET_;
      break;
    case MULIB_TYPEINFER_SUBTYPE_MEET_:
      first_op = MULIB_TYPEINFER_SUBTYPE_JOIN_;
      break;
    }
  }
  status = mulib_typeinfer_subtype_visit_(walk, first_left, first_right, first_op,
                                         depth_left - 1, &first);
  if (status != MULIB_TYPEINFER_OK)
    return status;
  out->height += first.height;
  if (op == MULIB_TYPEINFER_SUBTYPE_CHECK_ && !first.value) {
    out->value = 0;
  } else {
    status = mulib_typeinfer_subtype_visit_(walk, second_left, second_right, op,
                                           depth_left - 1, &second);
    if (status != MULIB_TYPEINFER_OK)
      return status;
    if (second.height > first.height)
      out->height = second.height + 1;
    if (op == MULIB_TYPEINFER_SUBTYPE_CHECK_) {
      out->value = second.value;
    } else if (first.value == first_left && second.value == second_left) {
      out->value = left_id;
    } else if (first.value == first_right && second.value == second_right) {
      out->value = right_id;
    } else {
      status = mulib_typeinfer_subtype_make_(walk, kind, first.value, second.value, &out->value);
      if (status != MULIB_TYPEINFER_OK)
        return status;
    }
  }

  if (walk->count == walk->capacity / 2) {
    if (!walk->work)
      return MULIB_TYPEINFER_LIMIT;
    status = mulib_typeinfer_subtype_grow_(walk);
    if (status != MULIB_TYPEINFER_OK)
      return status;
  }
  slot = mulib_typeinfer_subtype_slot_(walk, walk->memo, walk->capacity, left_id, right_id, op);
  if (!slot)
    return MULIB_TYPEINFER_LIMIT;
  slot->left = left_id;
  slot->right = right_id;
  slot->op = op;
  slot->result = *out;
  ++walk->count;
  return MULIB_TYPEINFER_OK;
}

static mulib_typeinfer_status_t mulib_typeinfer_subtype_run_(
    const mulib_typeinfer_types_t *types, mulib_typeinfer_types_t *writable,
    mulib_typeinfer_type_id_t left, mulib_typeinfer_type_id_t right,
    mulib_typeinfer_subtype_op_ op, const mulib_typeinfer_subtype_limits_t *limits,
    size_t *out) {
  mulib_typeinfer_subtype_walk_ walk = { types, writable, NULL, 0, 0, 65536 };
  size_t depth = 256;
  size_t old_count = writable ? writable->count : 0;
  mulib_typeinfer_subtype_result_ result;
  mulib_typeinfer_status_t status;
  if (limits) {
    if (limits->max_work)
      walk.work = limits->max_work;
    if (limits->max_depth && limits->max_depth < depth)
      depth = limits->max_depth;
  }
  status = mulib_typeinfer_subtype_visit_(&walk, left, right, op, depth, &result);
  free(walk.memo);
  if (status == MULIB_TYPEINFER_OK)
    *out = result.value;
  else if (writable)
    writable->count = old_count;
  return status;
}

mulib_typeinfer_status_t mulib_typeinfer_is_subtype(
    const mulib_typeinfer_types_t *types, mulib_typeinfer_type_id_t sub,
    mulib_typeinfer_type_id_t super, const mulib_typeinfer_subtype_limits_t *limits,
    int *out) {
  size_t result;
  mulib_typeinfer_status_t status;
  if (!out)
    return MULIB_TYPEINFER_INVALID;
  status = mulib_typeinfer_subtype_run_(types, NULL, sub, super, MULIB_TYPEINFER_SUBTYPE_CHECK_,
                                       limits, &result);
  if (status == MULIB_TYPEINFER_OK)
    *out = (int)result;
  return status;
}

mulib_typeinfer_status_t mulib_typeinfer_join(
    mulib_typeinfer_types_t *types, mulib_typeinfer_type_id_t a,
    mulib_typeinfer_type_id_t b, const mulib_typeinfer_subtype_limits_t *limits,
    mulib_typeinfer_type_id_t *out) {
  if (!out)
    return MULIB_TYPEINFER_INVALID;
  return mulib_typeinfer_subtype_run_(types, types, a, b, MULIB_TYPEINFER_SUBTYPE_JOIN_,
                                     limits, out);
}

mulib_typeinfer_status_t mulib_typeinfer_meet(
    mulib_typeinfer_types_t *types, mulib_typeinfer_type_id_t a,
    mulib_typeinfer_type_id_t b, const mulib_typeinfer_subtype_limits_t *limits,
    mulib_typeinfer_type_id_t *out) {
  if (!out)
    return MULIB_TYPEINFER_INVALID;
  return mulib_typeinfer_subtype_run_(types, types, a, b, MULIB_TYPEINFER_SUBTYPE_MEET_,
                                     limits, out);
}

#ifdef __cplusplus
}
#endif
#endif
