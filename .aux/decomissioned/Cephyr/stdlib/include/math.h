#ifndef _CEPHYR_MATH_H
#define _CEPHYR_MATH_H

/*
 * C11 §7.12 <math.h>, exact-operations subset.
 *
 * Only operations that are exactly representable in IEEE-754 binary32/binary64
 * are provided: classification, sign manipulation, rounding, decomposition and
 * exact remainder.  Transcendental and inexactly-rounded functions (sqrt, pow,
 * exp, log, sin, ...) are NOT implemented; see stdlib/README.md for the
 * complete inventory.  Long double variants are not provided.
 */

/* Classification results (§7.12.3.1). */
#define FP_NAN       0
#define FP_INFINITE  1
#define FP_ZERO      2
#define FP_SUBNORMAL 3
#define FP_NORMAL    4

/* §7.12.1 error handling.  The runtime reports range and domain errors both
   through errno and through the floating-point exception flags. */
#define MATH_ERRNO     1
#define MATH_ERREXCEPT 2
#define math_errhandling (MATH_ERRNO | MATH_ERREXCEPT)

/* §7.12.3 ilogb() special values. */
#define FP_ILOGB0   (-2147483647 - 1)
#define FP_ILOGBNAN 2147483647

/* §7.12.3 classification, sign and constant helpers.  The library functions
   are always defined; the macros select the operand's own format so that a
   float subnormal is not reclassified after promotion to double. */
int __cephyr_fpclassify_d(double);
int __cephyr_fpclassify_f(float);
int __cephyr_signbit_d(double);
int __cephyr_signbit_f(float);
int __cephyr_isfinite_d(double);
int __cephyr_isfinite_f(float);
int __cephyr_isinf_d(double);
int __cephyr_isinf_f(float);
int __cephyr_isnan_d(double);
int __cephyr_isnan_f(float);
int __cephyr_isnormal_d(double);
int __cephyr_isnormal_f(float);

float __cephyr_math_inff(void);
double __cephyr_math_inf(void);
float __cephyr_math_nanf(void);
double __cephyr_math_nan(void);

#if defined(__CEPHYR__)
/* The Cephyr frontend rejects out-of-range floating constants, so these are
   function calls rather than constant expressions.  This is a documented
   deviation from §7.12.3; see stdlib/README.md. */
#define HUGE_VAL  (__cephyr_math_inf())
#define HUGE_VALF (__cephyr_math_inff())
#define INFINITY  (__cephyr_math_inff())
#define NAN       (__cephyr_math_nanf())
#else
#define HUGE_VAL  (__builtin_huge_val())
#define HUGE_VALF (__builtin_huge_valf())
#define INFINITY  (__builtin_inff())
#define NAN       (__builtin_nanf(""))
#endif

#define fpclassify(x) _Generic((x), float: __cephyr_fpclassify_f, \
                               default: __cephyr_fpclassify_d)(x)
#define signbit(x) _Generic((x), float: __cephyr_signbit_f, \
                            default: __cephyr_signbit_d)(x)
#define isfinite(x) _Generic((x), float: __cephyr_isfinite_f, \
                             default: __cephyr_isfinite_d)(x)
#define isinf(x) _Generic((x), float: __cephyr_isinf_f, \
                          default: __cephyr_isinf_d)(x)
#define isnan(x) _Generic((x), float: __cephyr_isnan_f, \
                          default: __cephyr_isnan_d)(x)
#define isnormal(x) _Generic((x), float: __cephyr_isnormal_f, \
                             default: __cephyr_isnormal_d)(x)

/* §7.12.7 absolute value, sign copy, maximum and minimum. */
double fabs(double);
float fabsf(float);
double copysign(double, double);
float copysignf(float, float);
double fmax(double, double);
float fmaxf(float, float);
double fmin(double, double);
float fminf(float, float);
double fdim(double, double);
float fdimf(float, float);

/* §7.12.9 rounding. */
double trunc(double);
float truncf(float);
double floor(double);
float floorf(float);
double ceil(double);
float ceilf(float);
double round(double);
float roundf(float);
double rint(double);
float rintf(float);
double nearbyint(double);
float nearbyintf(float);
long lround(double);
long lroundf(float);
long long llround(double);
long long llroundf(float);
long lrint(double);
long lrintf(float);
long long llrint(double);
long long llrintf(float);

/* §7.12.6 exponent manipulation. */
double frexp(double, int *);
float frexpf(float, int *);
double ldexp(double, int);
float ldexpf(float, int);
double scalbn(double, int);
float scalbnf(float, int);
int ilogb(double);
int ilogbf(float);
double logb(double);
float logbf(float);

/* §7.12.12 remainder and next value. */
double fmod(double, double);
float fmodf(float, float);
double modf(double, double *);
float modff(float, float *);
double nextafter(double, double);
float nextafterf(float, float);

#endif
