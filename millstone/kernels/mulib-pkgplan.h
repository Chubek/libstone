/** @file mulib-pkgplan.h
 * @brief Resolve a selected package closure with version bounds, conflicts and
 * install order. See manual/boot-tools.md for linkage and ownership.
 */
#ifndef MULIB_PKGPLAN_H
#define MULIB_PKGPLAN_H
#include "mulib-semver.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  const char *name;
  mulib_semver_t version;
} mulib_pkgplan_item_t;
/* A zero upper bound means unbounded. Conflict edges are directional
 * declarations but exclude coexistence in either selection order. */
typedef struct {
  size_t owner;
  const char *name;
  mulib_semver_t min, max_exclusive;
  int conflict;
} mulib_pkgplan_rule_t;
enum {
  MULIB_PKGPLAN_INVALID = -1,
  MULIB_PKGPLAN_MISSING = -2,
  MULIB_PKGPLAN_CONFLICT = -3,
  MULIB_PKGPLAN_CYCLE = -4
};
static inline int mulib_pkgplan_match(const mulib_pkgplan_item_t *item,
                                      const mulib_pkgplan_rule_t *r) {
  return !strcmp(item->name, r->name) &&
         mulib_semver_compare(item->version, r->min) >= 0 &&
         (!(r->max_exclusive.major || r->max_exclusive.minor ||
            r->max_exclusive.patch) ||
          mulib_semver_compare(item->version, r->max_exclusive) < 0);
}
/* One candidate per name. roots includes any packages to keep installed.
 * state and order have n slots each. Only consume order on success. */
static inline int mulib_pkgplan_order(const mulib_pkgplan_item_t *items,
                                      size_t n,
                                      const mulib_pkgplan_rule_t *rules,
                                      size_t nr, const size_t *roots,
                                      size_t count, size_t *state,
                                      size_t *order, size_t *used) {
  if (!items || (!rules && nr) || (!roots && count) || !state || !order ||
      !used)
    return MULIB_PKGPLAN_INVALID;
  for (size_t i = 0; i < n; i++) {
    if (!items[i].name || !*items[i].name)
      return MULIB_PKGPLAN_INVALID;
    for (size_t j = 0; j < i; j++)
      if (!strcmp(items[i].name, items[j].name))
        return MULIB_PKGPLAN_INVALID;
    state[i] = 0; /* 0 absent, otherwise 1 + unmet prerequisites */
  }
  for (size_t i = 0; i < nr; i++)
    if (rules[i].owner >= n || !rules[i].name || !*rules[i].name)
      return MULIB_PKGPLAN_INVALID;
  size_t selected = 0;
  for (size_t i = 0; i < count; i++) {
    if (roots[i] >= n)
      return MULIB_PKGPLAN_INVALID;
    if (!state[roots[i]]) {
      state[roots[i]] = 1;
      order[selected++] = roots[i];
    }
  }
  for (size_t i = 0; i < selected; i++)
    for (size_t j = 0; j < nr; j++) {
      const mulib_pkgplan_rule_t *r = rules + j;
      if (r->owner != order[i] || r->conflict)
        continue;
      size_t k = 0;
      while (k < n && !mulib_pkgplan_match(items + k, r))
        k++;
      if (k == n)
        return MULIB_PKGPLAN_MISSING;
      if (state[r->owner] == SIZE_MAX)
        return MULIB_PKGPLAN_INVALID;
      state[r->owner]++;
      if (!state[k]) {
        state[k] = 1;
        order[selected++] = k;
      }
    }
  for (size_t j = 0; j < nr; j++) {
    const mulib_pkgplan_rule_t *r = rules + j;
    if (state[r->owner] && r->conflict)
      for (size_t k = 0; k < n; k++)
        if (state[k] && mulib_pkgplan_match(items + k, r))
          return MULIB_PKGPLAN_CONFLICT;
  }

  /* Kahn queue reuses the closure buffer. Each edge contributes once,
     including repeated constraints on the same pair of packages. */
  size_t ready = 0;
  for (size_t i = 0; i < n; i++)
    if (state[i] == 1)
      order[ready++] = i;
  for (size_t i = 0; i < ready; i++) {
    for (size_t j = 0; j < nr; j++) {
      const mulib_pkgplan_rule_t *r = rules + j;
      if (!r->conflict && state[r->owner] &&
          !strcmp(items[order[i]].name, r->name)) {
        if (--state[r->owner] == 1)
          order[ready++] = r->owner;
      }
    }
  }
  if (ready != selected)
    return MULIB_PKGPLAN_CYCLE;
  *used = ready;
  return 0;
}
#ifdef __cplusplus
}
#endif
#endif
