/** @file mulib-e820-fit.h
 * @brief Find an aligned BIOS RAM window while excluding reserved overlaps.
 * See manual/boot-tools.md for linkage and ownership.
 */
#ifndef MULIB_E820_FIT_H
#define MULIB_E820_FIT_H
#include "mulib-bios.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Search [low,high) for the lowest fit in a single enabled type-1 record.
 * Include the loader and existing allocations as type-2 reservations.
 * 0 found, 1 no fit, -1 invalid. No address is dereferenced. */
static inline int mulib_e820_fit(const mulib_bios_memory_t *map, size_t count,
                                 uint64_t low, uint64_t high, uint64_t size,
                                 uint64_t align, uint64_t *base) {
  if (!map || !base || low >= high || !size || !align || (align & (align - 1)))
    return -1;
  uint64_t best = high;
  for (size_t i = 0; i < count; i++) {
    const mulib_bios_memory_t *m = map + i;
    if (!(m->attributes & 1) || !m->length)
      continue;
    if (m->length - 1 > UINT64_MAX - m->base)
      return -1;
    if (m->type != 1 || m->base >= best)
      continue;
    uint64_t pos = m->base > low ? m->base : low;
    uint64_t end = m->length > high - m->base ? high : m->base + m->length;
    while (pos < end && pos < best) {
      uint64_t pad = (-pos) & (align - 1);
      if (pad >= end - pos)
        break;
      pos += pad;
      if (size > end - pos || pos >= best)
        break;
      uint64_t next = pos;
      for (size_t j = 0; j < count; j++) {
        const mulib_bios_memory_t *r = map + j;
        if (r->type == 1 || !(r->attributes & 1) || !r->length ||
            r->base >= pos + size)
          continue;
        uint64_t limit =
            r->length > high - r->base ? high : r->base + r->length;
        if (limit > next)
          next = limit;
      }
      if (next == pos) {
        best = pos;
        break;
      }
      pos = next;
    }
  }
  if (best == high)
    return 1;
  *base = best;
  return 0;
}
#ifdef __cplusplus
}
#endif
#endif
