/* Hedley - https://nemequ.github.io/hedley
 * Created by Evan Nemerson <evan@nemerson.com>
 * 
 * To the extent possible under law, the author(s) have dedicated all
 * copyright and related and neighboring rights to this software to
 * the public domain worldwide. This software is distributed without
 * any warranty.
 */

#ifndef HEDLEY_H
#define HEDLEY_H

// Placeholder - download full hedley.h from:
// https://raw.githubusercontent.com/nemequ/hedley/master/hedley.h

#define HEDLEY_VERSION_ENCODE(major,minor,revision) (((major) * 1000000) + ((minor) * 1000) + (revision))
#define HEDLEY_VERSION HEDLEY_VERSION_ENCODE(15,0,0)

// Basic macros for demonstration
#define HEDLEY_PUBLIC __attribute__((visibility("default")))
#define HEDLEY_ALWAYS_INLINE __attribute__((always_inline)) inline
#define HEDLEY_NEVER_INLINE __attribute__((noinline))
#define HEDLEY_PREDICT_TRUE(expr, probability) __builtin_expect(!!(expr), 1)
#define HEDLEY_PREDICT_FALSE(expr, probability) __builtin_expect(!!(expr), 0)
#define HEDLEY_LIKELY(expr) __builtin_expect(!!(expr), 1)
#define HEDLEY_UNLIKELY(expr) __builtin_expect(!!(expr), 0)
#define HEDLEY_UNREACHABLE() __builtin_unreachable()
#define HEDLEY_NON_NULL(...) __attribute__((nonnull(__VA_ARGS__)))
#define HEDLEY_RESTRICT __restrict__

#endif /* HEDLEY_H */
