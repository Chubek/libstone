/** @file mulib-pdfoptimize.h
 * @brief Reachability, object relocation and byte accounting for PDF pruning.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_PDFOPTIMIZE once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-pdfoptimize.md for scope and limitations.
 */
#ifndef MULIB_PDFOPTIMIZE_H
#define MULIB_PDFOPTIMIZE_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif
/** A directed reference from one 1-based object number to another. */
typedef struct mulib_pdfoptimize_edge
{
  size_t from, to;
} mulib_pdfoptimize_edge_t;
/** Mark objects reachable from root. reachable must hold objects+1 bytes;
 * index 0 is unused and index 1..objects receive 0 or 1. Returns 1 on
 * success and clears the map before traversing. */
int mulib_pdfoptimize_reachable (size_t objects,
                                 const mulib_pdfoptimize_edge_t *edges,
                                 size_t edge_count, size_t root,
                                 unsigned char *reachable, size_t capacity);
/** Assign compact 1-based destination numbers in ascending source order.
 * Unreachable objects map to 0. relocate must hold objects+1 entries. */
int mulib_pdfoptimize_relocate (size_t objects,
                                const unsigned char *reachable,
                                size_t *relocate, size_t capacity,
                                size_t *kept);
/** Sum retained and dropped object sizes. sizes must hold objects+1 entries
 * indexed by 1-based object number. */
int mulib_pdfoptimize_savings (size_t objects, const size_t *sizes,
                               const unsigned char *reachable,
                               size_t *kept_bytes, size_t *dropped_bytes);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_PDFOPTIMIZE_H */
#if defined(MULIB_IMPL_PDFOPTIMIZE) && !defined(MULIB_PDFOPTIMIZE_H_IMPLEMENTED)
#define MULIB_PDFOPTIMIZE_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_pdfoptimize_adj
{
  size_t *head, *next, *to, *stack;
} mulib_pdfoptimize_adj_t;
static void
mulib_pdfoptimize_free_ (mulib_pdfoptimize_adj_t *a)
{
  if (a)
    {
      free (a->head);
      free (a->next);
      free (a->to);
      free (a->stack);
      memset (a, 0, sizeof (*a));
    }
}
int
mulib_pdfoptimize_reachable (size_t objects,
                             const mulib_pdfoptimize_edge_t *edges,
                             size_t edge_count, size_t root,
                             unsigned char *reachable, size_t capacity)
{
  mulib_pdfoptimize_adj_t a = { 0 };
  size_t top = 0;
  if (!objects || objects > SIZE_MAX / sizeof (size_t) - 1 || !reachable
      || capacity < objects + 1 || !root || root > objects
      || (!edges && edge_count) || edge_count > SIZE_MAX / sizeof (size_t))
    return 0;
  memset (reachable, 0, objects + 1);
  a.head = (size_t *)malloc ((objects + 1) * sizeof (*a.head));
  a.next = edge_count ? (size_t *)malloc (edge_count * sizeof (*a.next)) : NULL;
  a.to = edge_count ? (size_t *)malloc (edge_count * sizeof (*a.to)) : NULL;
  a.stack = (size_t *)malloc ((objects + 1) * sizeof (*a.stack));
  if (!a.head || (edge_count && (!a.next || !a.to)) || !a.stack)
    goto fail;
  for (size_t i = 0; i <= objects; ++i)
    a.head[i] = SIZE_MAX;
  for (size_t i = 0; i < edge_count; ++i)
    {
      if (!edges[i].from || edges[i].from > objects || !edges[i].to
          || edges[i].to > objects)
        goto fail;
      a.next[i] = a.head[edges[i].from];
      a.to[i] = edges[i].to;
      a.head[edges[i].from] = i;
    }
  reachable[root] = 1;
  a.stack[top++] = root;
  while (top)
    {
      size_t object = a.stack[--top];
      for (size_t edge = a.head[object]; edge != SIZE_MAX; edge = a.next[edge])
        if (!reachable[a.to[edge]])
          {
            reachable[a.to[edge]] = 1;
            a.stack[top++] = a.to[edge];
          }
    }
  mulib_pdfoptimize_free_ (&a);
  return 1;
fail:
  mulib_pdfoptimize_free_ (&a);
  return 0;
}
int
mulib_pdfoptimize_relocate (size_t objects, const unsigned char *reachable,
                            size_t *relocate, size_t capacity, size_t *kept)
{
  size_t next = 0;
  if (!objects || objects > SIZE_MAX / sizeof (size_t) - 1 || !reachable
      || !relocate || !kept || capacity < objects + 1)
    return 0;
  relocate[0] = 0;
  for (size_t i = 1; i <= objects; ++i)
    relocate[i] = reachable[i] ? ++next : 0;
  *kept = next;
  return 1;
}
int
mulib_pdfoptimize_savings (size_t objects, const size_t *sizes,
                           const unsigned char *reachable,
                           size_t *kept_bytes, size_t *dropped_bytes)
{
  size_t kept = 0, dropped = 0;
  if (!objects || !sizes || !reachable || !kept_bytes || !dropped_bytes)
    return 0;
  for (size_t i = 1; i <= objects; ++i)
    {
      size_t *target = reachable[i] ? &kept : &dropped;
      if (*target > SIZE_MAX - sizes[i])
        return 0;
      *target += sizes[i];
    }
  *kept_bytes = kept;
  *dropped_bytes = dropped;
  return 1;
}
#ifdef __cplusplus
}
#endif
#endif
