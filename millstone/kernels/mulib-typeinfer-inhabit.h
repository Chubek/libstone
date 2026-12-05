/**
 * @file mulib-typeinfer-inhabit.h
 * @brief Bounded type-directed term synthesis for simply typed lambda calculus.
 *
 * Define MULIB_IMPL_TYPEINFER_INHABIT in one translation unit for the implementation.
 */
#ifndef MULIB_TYPEINFER_INHABIT_H
#define MULIB_TYPEINFER_INHABIT_H

#include "mulib-typeinfer-core.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Synthesize a term of `goal` in the given context, where later bindings shadow
 * earlier ones. `types` is a valid, interned core type store. `context` may be
 * NULL when `context_count` is zero.
 *
 * The search uses exact type equality, annotated lambdas, pairs, context
 * variables, applications, projections, and canonical unit, false, and zero
 * literals. Type variables, top, and bottom are opaque atoms.
 *
 * `max_depth` bounds nested searches and elimination paths and is capped at
 * 128. `max_steps` bounds search work, including context checks and emitted
 * nodes. Either zero budget prevents search. A depth limit that cuts off an
 * alternative does not exclude success through another alternative.
 *
 * Both output pointers are required and must be separate from the inputs.
 * On OK, the caller owns `*out_nodes` (release with free), `*out_count` is
 * positive, and the root ID is `*out_count`. All other statuses leave both
 * outputs unchanged. NO_SOLUTION means the search exhausted its alternatives;
 * LIMIT means it could not do so within the budgets or representable size.
 * INVALID reports invalid arguments or inspected type IDs; OOM reports a
 * failed allocation.
 */
mulib_typeinfer_status_t mulib_typeinfer_inhabit(
    const mulib_typeinfer_types_t *types, mulib_typeinfer_type_id_t goal,
    const mulib_typeinfer_binding_t *context, size_t context_count,
    size_t max_depth, size_t max_steps, mulib_typeinfer_expr_t **out_nodes,
    size_t *out_count);

#ifdef __cplusplus
}
#endif

#endif /* MULIB_TYPEINFER_INHABIT_H */

#if defined(MULIB_IMPL_TYPEINFER_INHABIT) && !defined(MULIB_TYPEINFER_INHABIT_IMPLEMENTED)
#define MULIB_TYPEINFER_INHABIT_IMPLEMENTED

#include <stdint.h>
#include <stdlib.h>

typedef struct mulib_typeinfer_inhabit_scope_ {
  const struct mulib_typeinfer_inhabit_scope_ *previous;
  mulib_typeinfer_binding_t binding;
  size_t distinct_types;
} mulib_typeinfer_inhabit_scope_;

typedef struct mulib_typeinfer_inhabit_goal_ {
  const struct mulib_typeinfer_inhabit_goal_ *previous;
  const mulib_typeinfer_inhabit_scope_ *scope;
  mulib_typeinfer_type_id_t type;
} mulib_typeinfer_inhabit_goal_;

/* A neutral term from its last elimination back to the head variable.
 * The operand is the variable name or the argument type of an application. */
typedef struct mulib_typeinfer_inhabit_path_ {
  const struct mulib_typeinfer_inhabit_path_ *previous;
  mulib_typeinfer_expr_kind_t kind;
  size_t operand;
} mulib_typeinfer_inhabit_path_;

typedef struct mulib_typeinfer_inhabit_search_ {
  const mulib_typeinfer_types_t *types;
  const mulib_typeinfer_binding_t *context;
  size_t context_count;
  size_t steps;
  mulib_typeinfer_expr_t *nodes;
  size_t count;
  size_t capacity;
} mulib_typeinfer_inhabit_search_;

static int
mulib_typeinfer_inhabit_tick_(mulib_typeinfer_inhabit_search_ *search)
{
  if (!search->steps)
    return 0;
  --search->steps;
  return 1;
}

static mulib_typeinfer_status_t
mulib_typeinfer_inhabit_emit_(mulib_typeinfer_inhabit_search_ *search,
                            mulib_typeinfer_expr_kind_t kind, size_t a,
                            size_t b, size_t c, mulib_typeinfer_expr_id_t *out)
{
  if (!mulib_typeinfer_inhabit_tick_(search))
    return MULIB_TYPEINFER_LIMIT;
  if (search->count == search->capacity)
    {
      const size_t max_capacity = SIZE_MAX / sizeof(*search->nodes);
      size_t capacity;
      mulib_typeinfer_expr_t *nodes;
      if (search->capacity == max_capacity)
        return MULIB_TYPEINFER_LIMIT;
      if (!search->capacity)
        capacity = max_capacity < 16 ? max_capacity : 16;
      else if (search->capacity <= max_capacity / 2)
        capacity = search->capacity * 2;
      else
        capacity = max_capacity;
      nodes = (mulib_typeinfer_expr_t *)realloc(search->nodes,
                                               capacity * sizeof(*nodes));
      if (!nodes)
        return MULIB_TYPEINFER_OOM;
      search->nodes = nodes;
      search->capacity = capacity;
    }
  const mulib_typeinfer_expr_t node = {kind, a, b, c};
  search->nodes[search->count++] = node;
  *out = search->count;
  return MULIB_TYPEINFER_OK;
}

static mulib_typeinfer_status_t
mulib_typeinfer_inhabit_solve_(mulib_typeinfer_inhabit_search_ *search,
                             const mulib_typeinfer_inhabit_goal_ *previous,
                             const mulib_typeinfer_inhabit_scope_ *scope,
                             mulib_typeinfer_type_id_t type, size_t depth,
                             mulib_typeinfer_expr_id_t *out);

static mulib_typeinfer_status_t
mulib_typeinfer_inhabit_build_(mulib_typeinfer_inhabit_search_ *search,
                             const mulib_typeinfer_inhabit_goal_ *goal,
                             const mulib_typeinfer_inhabit_path_ *path,
                             size_t remaining, mulib_typeinfer_expr_id_t *out)
{
  mulib_typeinfer_expr_id_t head, arg = 0;
  mulib_typeinfer_status_t status;
  if (!path->previous)
    return mulib_typeinfer_inhabit_emit_(search, path->kind, path->operand, 0,
                                        0, out);
  status = mulib_typeinfer_inhabit_build_(search, goal, path->previous,
                                        remaining, &head);
  if (status != MULIB_TYPEINFER_OK)
    return status;
  if (path->kind == MULIB_TYPEINFER_EXPR_APPLY)
    {
      status = mulib_typeinfer_inhabit_solve_(search, goal, goal->scope,
                                            path->operand, remaining, &arg);
      if (status != MULIB_TYPEINFER_OK)
        return status;
    }
  return mulib_typeinfer_inhabit_emit_(search, path->kind, head, arg, 0, out);
}

/* Follow a binding's result types before trying to inhabit its argument
 * types. Only a path ending at the goal can yield a useful elimination. */
static mulib_typeinfer_status_t
mulib_typeinfer_inhabit_eliminate_(mulib_typeinfer_inhabit_search_ *search,
                                 const mulib_typeinfer_inhabit_goal_ *goal,
                                 const mulib_typeinfer_inhabit_path_ *path,
                                 mulib_typeinfer_type_id_t type,
                                 size_t remaining, mulib_typeinfer_expr_id_t *out)
{
  const mulib_typeinfer_type_t *node;
  mulib_typeinfer_inhabit_path_ next;
  mulib_typeinfer_status_t first, second;
  if (!mulib_typeinfer_inhabit_tick_(search))
    return MULIB_TYPEINFER_LIMIT;
  /* The core interns types after their component types. */
  if (type < goal->type)
    return MULIB_TYPEINFER_NO_SOLUTION;
  if (type == goal->type)
    {
      size_t mark = search->count;
      if (!remaining)
        return MULIB_TYPEINFER_LIMIT;
      first = mulib_typeinfer_inhabit_build_(search, goal, path, remaining, out);
      if (first != MULIB_TYPEINFER_OK)
        search->count = mark;
      return first;
    }
  node = mulib_typeinfer_type_get(search->types, type);
  if (!node)
    return MULIB_TYPEINFER_INVALID;
  if (node->kind != MULIB_TYPEINFER_ARROW && node->kind != MULIB_TYPEINFER_PRODUCT)
    return MULIB_TYPEINFER_NO_SOLUTION;
  if (!remaining)
    return MULIB_TYPEINFER_LIMIT;
  next.previous = path;
  if (node->kind == MULIB_TYPEINFER_ARROW)
    {
      next.kind = MULIB_TYPEINFER_EXPR_APPLY;
      next.operand = node->a;
      return mulib_typeinfer_inhabit_eliminate_(search, goal, &next, node->b,
                                               remaining - 1, out);
    }
  next.operand = 0;
  next.kind = MULIB_TYPEINFER_EXPR_FIRST;
  first = mulib_typeinfer_inhabit_eliminate_(search, goal, &next, node->a,
                                            remaining - 1, out);
  if (first != MULIB_TYPEINFER_NO_SOLUTION && first != MULIB_TYPEINFER_LIMIT)
    return first;
  next.kind = MULIB_TYPEINFER_EXPR_SECOND;
  second = mulib_typeinfer_inhabit_eliminate_(search, goal, &next, node->b,
                                             remaining - 1, out);
  return second == MULIB_TYPEINFER_NO_SOLUTION ? first : second;
}

static mulib_typeinfer_status_t
mulib_typeinfer_inhabit_binder_(mulib_typeinfer_inhabit_search_ *search,
                              const mulib_typeinfer_inhabit_scope_ *scope,
                              mulib_typeinfer_type_id_t type,
                              mulib_typeinfer_inhabit_scope_ *binder)
{
  const mulib_typeinfer_inhabit_scope_ *local;
  size_t name = scope ? scope->binding.name + 1 : 0;
  binder->previous = scope;
  binder->binding.type = type;
  binder->distinct_types = scope ? scope->distinct_types + 1 : 1;
  for (local = scope; local; local = local->previous)
    {
      if (!mulib_typeinfer_inhabit_tick_(search))
        return MULIB_TYPEINFER_LIMIT;
      if (local->binding.type == type)
        {
          binder->distinct_types = scope->distinct_types;
          break;
        }
    }
  for (;; ++name)
    {
      size_t i;
      for (local = scope; local; local = local->previous)
        {
          if (!mulib_typeinfer_inhabit_tick_(search))
            return MULIB_TYPEINFER_LIMIT;
          if (local->binding.name == name)
            break;
        }
      if (local)
        continue;
      for (i = 0; i < search->context_count; ++i)
        {
          if (!mulib_typeinfer_inhabit_tick_(search))
            return MULIB_TYPEINFER_LIMIT;
          if (search->context[i].name == name)
            break;
        }
      if (i == search->context_count)
        {
          binder->binding.name = name;
          return MULIB_TYPEINFER_OK;
        }
    }
}

static mulib_typeinfer_status_t
mulib_typeinfer_inhabit_intro_(mulib_typeinfer_inhabit_search_ *search,
                             const mulib_typeinfer_inhabit_goal_ *goal,
                             const mulib_typeinfer_type_t *type, size_t depth,
                             mulib_typeinfer_expr_id_t *out)
{
  mulib_typeinfer_expr_id_t a, b;
  mulib_typeinfer_status_t status;
  mulib_typeinfer_inhabit_scope_ binder;
  switch (type->kind)
    {
    case MULIB_TYPEINFER_UNIT:
      return mulib_typeinfer_inhabit_emit_(search, MULIB_TYPEINFER_EXPR_UNIT,
                                          0, 0, 0, out);
    case MULIB_TYPEINFER_BOOL:
      return mulib_typeinfer_inhabit_emit_(search, MULIB_TYPEINFER_EXPR_BOOL,
                                          0, 0, 0, out);
    case MULIB_TYPEINFER_INT:
      return mulib_typeinfer_inhabit_emit_(search, MULIB_TYPEINFER_EXPR_INT,
                                          0, 0, 0, out);
    case MULIB_TYPEINFER_ARROW:
      if (depth == 1)
        return MULIB_TYPEINFER_LIMIT;
      status = mulib_typeinfer_inhabit_binder_(search, goal->scope, type->a,
                                              &binder);
      if (status != MULIB_TYPEINFER_OK)
        return status;
      status = mulib_typeinfer_inhabit_solve_(search, goal, &binder, type->b,
                                            depth - 1, &b);
      if (status != MULIB_TYPEINFER_OK)
        return status;
      return mulib_typeinfer_inhabit_emit_(search, MULIB_TYPEINFER_EXPR_LAMBDA,
                                          binder.binding.name, b, type->a, out);
    case MULIB_TYPEINFER_PRODUCT:
      if (depth == 1)
        return MULIB_TYPEINFER_LIMIT;
      status = mulib_typeinfer_inhabit_solve_(search, goal, goal->scope,
                                            type->a, depth - 1, &a);
      if (status != MULIB_TYPEINFER_OK)
        return status;
      status = mulib_typeinfer_inhabit_solve_(search, goal, goal->scope,
                                            type->b, depth - 1, &b);
      if (status != MULIB_TYPEINFER_OK)
        return status;
      return mulib_typeinfer_inhabit_emit_(search, MULIB_TYPEINFER_EXPR_PAIR,
                                          a, b, 0, out);
    default:
      return MULIB_TYPEINFER_NO_SOLUTION;
    }
}

static mulib_typeinfer_status_t
mulib_typeinfer_inhabit_solve_(mulib_typeinfer_inhabit_search_ *search,
                             const mulib_typeinfer_inhabit_goal_ *previous,
                             const mulib_typeinfer_inhabit_scope_ *scope,
                             mulib_typeinfer_type_id_t type, size_t depth,
                             mulib_typeinfer_expr_id_t *out)
{
  const mulib_typeinfer_inhabit_goal_ *ancestor;
  const mulib_typeinfer_inhabit_scope_ *local;
  const mulib_typeinfer_type_t *node;
  mulib_typeinfer_inhabit_goal_ goal = {previous, scope, type};
  mulib_typeinfer_inhabit_path_ head = {NULL, MULIB_TYPEINFER_EXPR_VAR, 0};
  mulib_typeinfer_status_t result, status;
  size_t mark = search->count;
  size_t i;
  if (!mulib_typeinfer_inhabit_tick_(search))
    return MULIB_TYPEINFER_LIMIT;
  node = mulib_typeinfer_type_get(search->types, type);
  if (!node)
    return MULIB_TYPEINFER_INVALID;
  /* In a branch, the set of local assumption types only grows. Equal
   * cardinality therefore means equal available types; names are immaterial
   * because assumptions can be reused and our new names never shadow. */
  for (ancestor = previous; ancestor; ancestor = ancestor->previous)
    {
      if (!mulib_typeinfer_inhabit_tick_(search))
        return MULIB_TYPEINFER_LIMIT;
      if ((scope ? scope->distinct_types : 0)
          != (ancestor->scope ? ancestor->scope->distinct_types : 0))
        break;
      if (ancestor->type == type)
        return MULIB_TYPEINFER_NO_SOLUTION;
    }
  result = mulib_typeinfer_inhabit_intro_(search, &goal, node, depth, out);
  if (result != MULIB_TYPEINFER_NO_SOLUTION && result != MULIB_TYPEINFER_LIMIT)
    return result;
  search->count = mark;
  for (local = scope; local; local = local->previous)
    {
      head.operand = local->binding.name;
      status = mulib_typeinfer_inhabit_eliminate_(search, &goal, &head,
                                                 local->binding.type,
                                                 depth, out);
      if (status == MULIB_TYPEINFER_LIMIT)
        result = status;
      else if (status != MULIB_TYPEINFER_NO_SOLUTION)
        return status;
    }
  for (i = search->context_count; i; --i)
    {
      const mulib_typeinfer_binding_t *binding = &search->context[i - 1];
      size_t later;
      for (later = i; later < search->context_count; ++later)
        {
          if (!mulib_typeinfer_inhabit_tick_(search))
            return MULIB_TYPEINFER_LIMIT;
          if (search->context[later].name == binding->name)
            break;
        }
      if (later != search->context_count)
        continue;
      head.operand = binding->name;
      status = mulib_typeinfer_inhabit_eliminate_(search, &goal, &head,
                                                 binding->type, depth,
                                                 out);
      if (status == MULIB_TYPEINFER_LIMIT)
        result = status;
      else if (status != MULIB_TYPEINFER_NO_SOLUTION)
        return status;
    }
  return result;
}

mulib_typeinfer_status_t
mulib_typeinfer_inhabit(const mulib_typeinfer_types_t *types,
                       mulib_typeinfer_type_id_t goal,
                       const mulib_typeinfer_binding_t *context,
                       size_t context_count, size_t max_depth, size_t max_steps,
                       mulib_typeinfer_expr_t **out_nodes, size_t *out_count)
{
  mulib_typeinfer_inhabit_search_ search = {
      types, context, context_count, max_steps, NULL, 0, 0
  };
  mulib_typeinfer_expr_id_t root;
  mulib_typeinfer_status_t status;
  size_t i;
  if (!types || (!context && context_count) || !out_nodes || !out_count
      || context_count > SIZE_MAX / sizeof(*context)
      || !mulib_typeinfer_type_get(types, goal))
    return MULIB_TYPEINFER_INVALID;
  if (!max_depth || !max_steps)
    return MULIB_TYPEINFER_LIMIT;
  for (i = 0; i < context_count; ++i)
    {
      if (!mulib_typeinfer_inhabit_tick_(&search))
        return MULIB_TYPEINFER_LIMIT;
      if (!mulib_typeinfer_type_get(types, context[i].type))
        return MULIB_TYPEINFER_INVALID;
    }
  if (max_depth > 128)
    max_depth = 128;
  status = mulib_typeinfer_inhabit_solve_(&search, NULL, NULL, goal, max_depth,
                                        &root);
  if (status == MULIB_TYPEINFER_OK)
    {
      *out_nodes = search.nodes;
      *out_count = root;
    }
  else
    free(search.nodes);
  return status;
}

#endif /* MULIB_IMPL_TYPEINFER_INHABIT */
