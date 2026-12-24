#include <ctype.h>
#include <errno.h>
#include <fenv.h>
#include <inttypes.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static int digit_value(wint_t ch)
{
    if (ch >= '0' && ch <= '9')
        return (int)(ch - '0');
    if (ch >= 'a' && ch <= 'z')
        return (int)(ch - 'a') + 10;
    if (ch >= 'A' && ch <= 'Z')
        return (int)(ch - 'A') + 10;
    return -1;
}

static wint_t integer_char(const void *str, int wide, size_t index)
{
    return wide ? (wint_t)((const wchar_t *)str)[index]
                : ((const unsigned char *)str)[index];
}

static int integer_space(wint_t c)
{
    return c <= 0x7f && isspace((int)c);
}

/* The narrow and wide integer grammars are identical in the C locale.
   Index whole elements so a non-ASCII wide value cannot become a digit
   by truncation, and so the original end pointer needs no byte conversion. */
static unsigned long long
parse_magnitude(const void *str, size_t *end, int wide, int base,
                unsigned long long positive_limit,
                unsigned long long negative_limit, int *negative,
                int *overflow)
{
    size_t i = 0;
    unsigned long long value = 0;
    unsigned long long limit;
    unsigned long long cutoff;
    unsigned long long cutlim;
    size_t digits;

    *negative = 0;
    *overflow = 0;
    *end = 0;
    if (base != 0 && (base < 2 || base > 36)) {
        errno = EINVAL;
        return 0;
    }

    while (integer_space(integer_char(str, wide, i)))
        ++i;
    if (integer_char(str, wide, i) == '+' || integer_char(str, wide, i) == '-') {
        *negative = integer_char(str, wide, i) == '-';
        ++i;
    }

    if ((base == 0 || base == 16) && integer_char(str, wide, i) == '0') {
        wint_t prefix = integer_char(str, wide, i + 1);
        if (prefix == 'x' || prefix == 'X') {
            int digit = digit_value(integer_char(str, wide, i + 2));
            if (digit >= 0 && digit < 16) {
                base = 16;
                i += 2;
            }
        }
    }
    if (base == 0)
        base = integer_char(str, wide, i) == '0' ? 8 : 10;

    limit = *negative ? negative_limit : positive_limit;
    cutoff = limit / (unsigned)base;
    cutlim = limit % (unsigned)base;

    digits = i;
    for (;;) {
        int digit = digit_value(integer_char(str, wide, i));
        if (digit < 0 || digit >= base)
            break;
        if (value > cutoff ||
            (value == cutoff && (unsigned)digit > cutlim)) {
            *overflow = 1;
        } else if (!*overflow) {
            value = value * (unsigned)base + (unsigned)digit;
        }
        ++i;
    }

    if (i == digits)
        return 0;
    *end = i;
    if (*overflow) {
        errno = ERANGE;
        return limit;
    }
    return value;
}

static unsigned long long parse_unsigned(const void *str, size_t *end, int wide,
                                         int base, unsigned long long max)
{
    int negative;
    int overflow;
    unsigned long long value =
        parse_magnitude(str, end, wide, base, max, max, &negative, &overflow);

    if (overflow)
        return max;
    return negative ? 0ULL - value : value;
}

static long long parse_signed(const void *str, size_t *end, int wide, int base,
                              long long min, long long max)
{
    int negative;
    int overflow;
    unsigned long long negative_limit = 0ULL - (unsigned long long)min;
    unsigned long long value =
        parse_magnitude(str, end, wide, base, (unsigned long long)max,
                        negative_limit, &negative, &overflow);

    if (overflow)
        return negative ? min : max;
    if (negative)
        return value == negative_limit ? min : -(long long)value;
    return (long long)value;
}

unsigned long long strtoull(const char *str, char **end, int base)
{
    size_t size;
    unsigned long long value = parse_unsigned(str, &size, 0, base, ULLONG_MAX);
    if (end != NULL)
        *end = (char *)str + size;
    return value;
}

unsigned long strtoul(const char *str, char **end, int base)
{
    size_t size;
    unsigned long value =
        (unsigned long)parse_unsigned(str, &size, 0, base, ULONG_MAX);
    if (end != NULL)
        *end = (char *)str + size;
    return value;
}

long long strtoll(const char *str, char **end, int base)
{
    size_t size;
    long long value = parse_signed(str, &size, 0, base, LLONG_MIN, LLONG_MAX);
    if (end != NULL)
        *end = (char *)str + size;
    return value;
}

long strtol(const char *str, char **end, int base)
{
    size_t size;
    long value = (long)parse_signed(str, &size, 0, base, LONG_MIN, LONG_MAX);
    if (end != NULL)
        *end = (char *)str + size;
    return value;
}

unsigned long long wcstoull(const wchar_t *restrict str, wchar_t **restrict end,
                            int base)
{
    size_t size;
    unsigned long long value = parse_unsigned(str, &size, 1, base, ULLONG_MAX);
    if (end != NULL)
        *end = (wchar_t *)str + size;
    return value;
}

unsigned long wcstoul(const wchar_t *restrict str, wchar_t **restrict end, int base)
{
    size_t size;
    unsigned long value =
        (unsigned long)parse_unsigned(str, &size, 1, base, ULONG_MAX);
    if (end != NULL)
        *end = (wchar_t *)str + size;
    return value;
}

long long wcstoll(const wchar_t *restrict str, wchar_t **restrict end, int base)
{
    size_t size;
    long long value = parse_signed(str, &size, 1, base, LLONG_MIN, LLONG_MAX);
    if (end != NULL)
        *end = (wchar_t *)str + size;
    return value;
}

long wcstol(const wchar_t *restrict str, wchar_t **restrict end, int base)
{
    size_t size;
    long value = (long)parse_signed(str, &size, 1, base, LONG_MIN, LONG_MAX);
    if (end != NULL)
        *end = (wchar_t *)str + size;
    return value;
}

int atoi(const char *str)
{
    return (int)strtol(str, NULL, 10);
}

long atol(const char *str)
{
    return strtol(str, NULL, 10);
}

long long atoll(const char *str)
{
    return strtoll(str, NULL, 10);
}

int abs(int value)
{
    return value < 0 ? -value : value;
}

long labs(long value)
{
    return value < 0 ? -value : value;
}

long long llabs(long long value)
{
    return value < 0 ? -value : value;
}

div_t div(int numerator, int denominator)
{
    div_t result;
    result.quot = numerator / denominator;
    result.rem = numerator % denominator;
    return result;
}

ldiv_t ldiv(long numerator, long denominator)
{
    ldiv_t result;
    result.quot = numerator / denominator;
    result.rem = numerator % denominator;
    return result;
}

lldiv_t lldiv(long long numerator, long long denominator)
{
    lldiv_t result;
    result.quot = numerator / denominator;
    result.rem = numerator % denominator;
    return result;
}

intmax_t imaxabs(intmax_t value)
{
    return value < 0 ? -value : value;
}

imaxdiv_t imaxdiv(intmax_t numerator, intmax_t denominator)
{
    imaxdiv_t result;
    result.quot = numerator / denominator;
    result.rem = numerator % denominator;
    return result;
}

intmax_t strtoimax(const char *str, char **end, int base)
{
    return (intmax_t)strtoll(str, end, base);
}

uintmax_t strtoumax(const char *str, char **end, int base)
{
    return (uintmax_t)strtoull(str, end, base);
}

intmax_t wcstoimax(const wchar_t *restrict str, wchar_t **restrict end, int base)
{
    size_t size;
    intmax_t value =
        (intmax_t)parse_signed(str, &size, 1, base, INTMAX_MIN, INTMAX_MAX);
    if (end != NULL)
        *end = (wchar_t *)str + size;
    return value;
}

uintmax_t wcstoumax(const wchar_t *restrict str, wchar_t **restrict end, int base)
{
    size_t size;
    uintmax_t value = (uintmax_t)parse_unsigned(str, &size, 1, base, UINTMAX_MAX);
    if (end != NULL)
        *end = (wchar_t *)str + size;
    return value;
}

static void swap_bytes(unsigned char *lhs, unsigned char *rhs, size_t size)
{
    while (size != 0) {
        unsigned char temporary = *lhs;
        *lhs++ = *rhs;
        *rhs++ = temporary;
        --size;
    }
}

static void sift_down(unsigned char *base, size_t root, size_t count,
                      size_t size, int (*compare)(const void *, const void *))
{
    for (;;) {
        size_t child;
        size_t selected;

        if (root > (count - 1) / 2)
            return;
        child = root * 2 + 1;
        if (child >= count)
            return;
        selected = root;
        if (compare(base + selected * size, base + child * size) < 0)
            selected = child;
        if (child + 1 < count &&
            compare(base + selected * size, base + (child + 1) * size) < 0)
            selected = child + 1;
        if (selected == root)
            return;
        swap_bytes(base + root * size, base + selected * size, size);
        root = selected;
    }
}

void qsort(void *base_pointer, size_t count, size_t size,
           int (*compare)(const void *, const void *))
{
    unsigned char *base = (unsigned char *)base_pointer;
    size_t start;
    size_t end;

    if (count < 2 || size == 0)
        return;
    start = count / 2;
    while (start != 0) {
        --start;
        sift_down(base, start, count, size, compare);
    }
    end = count;
    while (end > 1) {
        --end;
        swap_bytes(base, base + end * size, size);
        sift_down(base, 0, end, size, compare);
    }
}

void *bsearch(const void *key, const void *base_pointer, size_t count,
              size_t size, int (*compare)(const void *, const void *))
{
    const unsigned char *base = (const unsigned char *)base_pointer;
    size_t low = 0;
    size_t high = count;

    while (low < high) {
        size_t middle = low + (high - low) / 2;
        const void *element = base + middle * size;
        int order = compare(key, element);
        if (order < 0)
            high = middle;
        else if (order > 0)
            low = middle + 1;
        else
            return (void *)element;
    }
    return NULL;
}

static uint64_t random_state = UINT64_C(1);


int rand(void)
{
    random_state = random_state * UINT64_C(6364136223846793005) +
                   UINT64_C(1442695040888963407);
    return (int)((random_state >> 33) & RAND_MAX);
}

void srand(unsigned seed)
{
    random_state = seed;
}

char *setlocale(int category, const char *locale)
{
    static char c_locale[] = "C";
    /* The native environment and the startup locale both use ASCII C. */
    if (category < LC_ALL || category > LC_TIME)
        return NULL;
    if (locale == NULL || *locale == '\0' || strcmp(locale, "C") == 0 ||
        strcmp(locale, "POSIX") == 0)
        return c_locale;
    return NULL;
}

struct lconv *localeconv(void)
{
    static char dot[] = ".";
    static char empty[] = "";
    static struct lconv conventions = {
        .decimal_point = dot,
        .thousands_sep = empty,
        .grouping = empty,
        .mon_decimal_point = empty,
        .mon_thousands_sep = empty,
        .mon_grouping = empty,
        .positive_sign = empty,
        .negative_sign = empty,
        .currency_symbol = empty,
        .frac_digits = CHAR_MAX,
        .p_cs_precedes = CHAR_MAX,
        .n_cs_precedes = CHAR_MAX,
        .p_sep_by_space = CHAR_MAX,
        .n_sep_by_space = CHAR_MAX,
        .p_sign_posn = CHAR_MAX,
        .n_sign_posn = CHAR_MAX,
        .int_curr_symbol = empty,
        .int_frac_digits = CHAR_MAX,
        .int_p_cs_precedes = CHAR_MAX,
        .int_n_cs_precedes = CHAR_MAX,
        .int_p_sep_by_space = CHAR_MAX,
        .int_n_sep_by_space = CHAR_MAX,
        .int_p_sign_posn = CHAR_MAX,
        .int_n_sign_posn = CHAR_MAX,
    };
    return &conventions;
}

static int decode_character(wchar_t *wide, const char *str, size_t size)
{
    unsigned char byte;
    if (str == NULL)
        return 0;
    if (size == 0 || (byte = (unsigned char)*str) > 0x7f) {
        errno = EILSEQ;
        return -1;
    }
    if (wide != NULL)
        *wide = (wchar_t)byte;
    return byte == '\0' ? 0 : 1;
}

static int encode_character(char *str, wchar_t wide)
{
    if ((unsigned int)wide > 0x7f) {
        errno = EILSEQ;
        return -1;
    }
    *str = (char)wide;
    return 1;
}

int mblen(const char *str, size_t size)
{
    return decode_character(NULL, str, size);
}

int mbtowc(wchar_t *wide, const char *str, size_t size)
{
    return decode_character(wide, str, size);
}

int wctomb(char *str, wchar_t wide)
{
    return str == NULL ? 0 : encode_character(str, wide);
}

size_t mbstowcs(wchar_t *wide, const char *str, size_t size)
{
    size_t i;
    for (i = 0; wide == NULL || i < size; ++i) {
        int result = decode_character(wide == NULL ? NULL : wide + i, str + i, 1);
        if (result < 0)
            return (size_t)-1;
        if (result == 0)
            break;
    }
    return i;
}

size_t wcstombs(char *str, const wchar_t *wide, size_t size)
{
    size_t i;
    for (i = 0; str == NULL || i < size; ++i) {
        char byte;
        if (encode_character(&byte, wide[i]) < 0)
            return (size_t)-1;
        if (str != NULL)
            str[i] = byte;
        if (byte == '\0')
            break;
    }
    return i;
}

/* --------------------------------------------------------------------------
 * C11 §7.12 <math.h>: the exactly-representable subset.
 *
 * Every operation below is exact in IEEE-754 binary64/binary32: it either
 * rearranges sign/exponent/mantissa bits or performs an integer computation on
 * the significand.  The float entry points delegate to the double core only
 * where the double intermediate is provably exact, so no double rounding can
 * occur.  Transcendental and inexactly-rounded functions are deliberately
 * absent rather than approximated.
 * ------------------------------------------------------------------------ */

#define CEPHYR_D_SIGN  UINT64_C(0x8000000000000000)
#define CEPHYR_D_EXP   UINT64_C(0x7ff0000000000000)
#define CEPHYR_D_MANT  UINT64_C(0x000fffffffffffff)
#define CEPHYR_D_BIAS  1023
#define CEPHYR_D_SHIFT 52

/* RV64IM has a fixed rounding mode and no exception flags, so the fenv
   helpers below degrade to no-ops there instead of failing to compile. */
#if defined(FE_INVALID)
#define CEPHYR_RAISE_INVALID() feraiseexcept(FE_INVALID)
#else
#define CEPHYR_RAISE_INVALID() ((void)0)
#endif

#if defined(FE_OVERFLOW)
#define CEPHYR_RAISE_OVERFLOW() feraiseexcept(FE_OVERFLOW)
#else
#define CEPHYR_RAISE_OVERFLOW() ((void)0)
#endif

#if defined(FE_DIVBYZERO)
#define CEPHYR_RAISE_DIVBYZERO() feraiseexcept(FE_DIVBYZERO)
#else
#define CEPHYR_RAISE_DIVBYZERO() ((void)0)
#endif

#define CEPHYR_F_SIGN  UINT32_C(0x80000000)
#define CEPHYR_F_EXP   UINT32_C(0x7f800000)
#define CEPHYR_F_MANT  UINT32_C(0x007fffff)
#define CEPHYR_F_BIAS  127
#define CEPHYR_F_SHIFT 23

static uint64_t cephyr_double_bits(double value)
{
    uint64_t bits;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

static double cephyr_double_from_bits(uint64_t bits)
{
    double value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static uint32_t cephyr_float_bits(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

static float cephyr_float_from_bits(uint32_t bits)
{
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

float __cephyr_math_inff(void)
{
    return cephyr_float_from_bits(CEPHYR_F_EXP);
}

double __cephyr_math_inf(void)
{
    return cephyr_double_from_bits(CEPHYR_D_EXP);
}

float __cephyr_math_nanf(void)
{
    return cephyr_float_from_bits(CEPHYR_F_EXP | UINT32_C(0x400000));
}

double __cephyr_math_nan(void)
{
    return cephyr_double_from_bits(CEPHYR_D_EXP | UINT64_C(0x8000000000000));
}

int __cephyr_fpclassify_d(double value)
{
    uint64_t bits = cephyr_double_bits(value);
    uint64_t exponent = bits & CEPHYR_D_EXP;

    if (exponent == CEPHYR_D_EXP)
        return (bits & CEPHYR_D_MANT) != 0 ? FP_NAN : FP_INFINITE;
    if (exponent == 0)
        return (bits & CEPHYR_D_MANT) != 0 ? FP_SUBNORMAL : FP_ZERO;
    return FP_NORMAL;
}

int __cephyr_fpclassify_f(float value)
{
    uint32_t bits = cephyr_float_bits(value);
    uint32_t exponent = bits & CEPHYR_F_EXP;

    if (exponent == CEPHYR_F_EXP)
        return (bits & CEPHYR_F_MANT) != 0 ? FP_NAN : FP_INFINITE;
    if (exponent == 0)
        return (bits & CEPHYR_F_MANT) != 0 ? FP_SUBNORMAL : FP_ZERO;
    return FP_NORMAL;
}

int __cephyr_signbit_d(double value)
{
    return (int)(cephyr_double_bits(value) >> 63);
}

int __cephyr_signbit_f(float value)
{
    return (int)(cephyr_float_bits(value) >> 31);
}

int __cephyr_isfinite_d(double value)
{
    return (cephyr_double_bits(value) & CEPHYR_D_EXP) != CEPHYR_D_EXP;
}

int __cephyr_isfinite_f(float value)
{
    return (cephyr_float_bits(value) & CEPHYR_F_EXP) != CEPHYR_F_EXP;
}

int __cephyr_isinf_d(double value)
{
    return (cephyr_double_bits(value) & ~CEPHYR_D_SIGN) == CEPHYR_D_EXP;
}

int __cephyr_isinf_f(float value)
{
    return (cephyr_float_bits(value) & ~CEPHYR_F_SIGN) == CEPHYR_F_EXP;
}

int __cephyr_isnan_d(double value)
{
    uint64_t bits = cephyr_double_bits(value);
    return (bits & CEPHYR_D_EXP) == CEPHYR_D_EXP &&
           (bits & CEPHYR_D_MANT) != 0;
}

int __cephyr_isnan_f(float value)
{
    uint32_t bits = cephyr_float_bits(value);
    return (bits & CEPHYR_F_EXP) == CEPHYR_F_EXP &&
           (bits & CEPHYR_F_MANT) != 0;
}

int __cephyr_isnormal_d(double value)
{
    return __cephyr_fpclassify_d(value) == FP_NORMAL;
}

int __cephyr_isnormal_f(float value)
{
    return __cephyr_fpclassify_f(value) == FP_NORMAL;
}

double fabs(double value)
{
    return cephyr_double_from_bits(cephyr_double_bits(value) & ~CEPHYR_D_SIGN);
}

float fabsf(float value)
{
    return cephyr_float_from_bits(cephyr_float_bits(value) & ~CEPHYR_F_SIGN);
}

double copysign(double magnitude, double sign)
{
    return cephyr_double_from_bits(
        (cephyr_double_bits(magnitude) & ~CEPHYR_D_SIGN) |
        (cephyr_double_bits(sign) & CEPHYR_D_SIGN));
}

float copysignf(float magnitude, float sign)
{
    return cephyr_float_from_bits(
        (cephyr_float_bits(magnitude) & ~CEPHYR_F_SIGN) |
        (cephyr_float_bits(sign) & CEPHYR_F_SIGN));
}

double fmax(double lhs, double rhs)
{
    if (__cephyr_isnan_d(lhs))
        return rhs;
    if (__cephyr_isnan_d(rhs))
        return lhs;
    if (lhs == 0.0 && rhs == 0.0) /* +0 wins over -0 */
        return cephyr_double_from_bits(cephyr_double_bits(lhs) &
                                       cephyr_double_bits(rhs));
    return lhs > rhs ? lhs : rhs;
}

float fmaxf(float lhs, float rhs)
{
    return (float)fmax((double)lhs, (double)rhs);
}

double fmin(double lhs, double rhs)
{
    if (__cephyr_isnan_d(lhs))
        return rhs;
    if (__cephyr_isnan_d(rhs))
        return lhs;
    if (lhs == 0.0 && rhs == 0.0) /* -0 wins over +0 */
        return cephyr_double_from_bits(cephyr_double_bits(lhs) |
                                       cephyr_double_bits(rhs));
    return lhs < rhs ? lhs : rhs;
}

float fminf(float lhs, float rhs)
{
    return (float)fmin((double)lhs, (double)rhs);
}

double fdim(double lhs, double rhs)
{
    double difference;

    if (__cephyr_isnan_d(lhs) || __cephyr_isnan_d(rhs))
        return lhs + rhs;
    difference = lhs - rhs;
    return difference > 0.0 ? difference : 0.0;
}

float fdimf(float lhs, float rhs)
{
    return (float)fdim((double)lhs, (double)rhs);
}

/* Truncation toward zero.  The result of a truncating operation on a value
   that is already integral is the value itself, so infinities and NaNs pass
   through unchanged. */
static double cephyr_trunc_d(double value)
{
    uint64_t bits = cephyr_double_bits(value);
    uint64_t exponent = (bits >> CEPHYR_D_SHIFT) & UINT64_C(0x7ff);

    if (exponent == UINT64_C(0x7ff))
        return value;
    if (exponent >= (uint64_t)CEPHYR_D_BIAS + CEPHYR_D_SHIFT)
        return value;
    if (exponent < CEPHYR_D_BIAS)
        return cephyr_double_from_bits(bits & CEPHYR_D_SIGN);
    return cephyr_double_from_bits(
        bits & ~(CEPHYR_D_MANT >> (exponent - CEPHYR_D_BIAS)));
}

static double cephyr_floor_d(double value)
{
    uint64_t bits = cephyr_double_bits(value);
    uint64_t exponent = (bits >> CEPHYR_D_SHIFT) & UINT64_C(0x7ff);
    double truncated;

    if (exponent == UINT64_C(0x7ff))
        return value;
    truncated = cephyr_trunc_d(value);
    if (truncated == value)
        return value;
    return (bits & CEPHYR_D_SIGN) != 0 ? truncated - 1.0 : truncated;
}

static double cephyr_ceil_d(double value)
{
    uint64_t bits = cephyr_double_bits(value);
    uint64_t exponent = (bits >> CEPHYR_D_SHIFT) & UINT64_C(0x7ff);
    double truncated;

    if (exponent == UINT64_C(0x7ff))
        return value;
    truncated = cephyr_trunc_d(value);
    if (truncated == value)
        return value;
    return (bits & CEPHYR_D_SIGN) != 0 ? truncated : truncated + 1.0;
}

double trunc(double value)
{
    return cephyr_trunc_d(value);
}

float truncf(float value)
{
    return (float)cephyr_trunc_d((double)value);
}

double floor(double value)
{
    return cephyr_floor_d(value);
}

float floorf(float value)
{
    return (float)cephyr_floor_d((double)value);
}

double ceil(double value)
{
    return cephyr_ceil_d(value);
}

float ceilf(float value)
{
    return (float)cephyr_ceil_d((double)value);
}

double round(double value)
{
    uint64_t exponent = (cephyr_double_bits(value) >> CEPHYR_D_SHIFT) &
                        UINT64_C(0x7ff);
    double truncated;
    double fraction;

    if (exponent == UINT64_C(0x7ff))
        return value;
    truncated = cephyr_trunc_d(value);
    fraction = value - truncated; /* exact by Sterbenz */
    if (fraction >= 0.5)
        return truncated + 1.0;
    if (fraction <= -0.5)
        return truncated - 1.0;
    return truncated;
}

float roundf(float value)
{
    return (float)round((double)value);
}

/* Round to an integral value in the current rounding direction. */
static double cephyr_rint_d(double value)
{
    uint64_t exponent = (cephyr_double_bits(value) >> CEPHYR_D_SHIFT) &
                        UINT64_C(0x7ff);
    double truncated;
    double fraction;
    double half;

    if (exponent == UINT64_C(0x7ff))
        return value;
#if defined(FE_DOWNWARD) && defined(FE_UPWARD) && defined(FE_TOWARDZERO)
    {
        int mode = fegetround();

        if (mode == FE_DOWNWARD)
            return cephyr_floor_d(value);
        if (mode == FE_UPWARD)
            return cephyr_ceil_d(value);
        if (mode == FE_TOWARDZERO)
            return cephyr_trunc_d(value);
    }
#endif

    /* FE_TONEAREST (the only mode on RV64IM): ties go to the even neighbour. */
    truncated = cephyr_trunc_d(value);
    fraction = value - truncated;
    if (fraction > 0.5)
        return truncated + 1.0;
    if (fraction < -0.5)
        return truncated - 1.0;
    if (fraction == 0.5 || fraction == -0.5) {
        half = truncated / 2.0; /* exact: |truncated| < 2^52 here */
        if (half != cephyr_trunc_d(half))
            return fraction > 0.0 ? truncated + 1.0 : truncated - 1.0;
    }
    return truncated;
}

double rint(double value)
{
    return cephyr_rint_d(value);
}

float rintf(float value)
{
    return (float)cephyr_rint_d((double)value);
}

double nearbyint(double value)
{
    return cephyr_rint_d(value);
}

float nearbyintf(float value)
{
    return (float)cephyr_rint_d((double)value);
}

static long cephyr_lround_d(double value)
{
    double rounded = round(value);

    if (!(rounded >= -9223372036854775808.0 &&
          rounded < 9223372036854775808.0)) {
        CEPHYR_RAISE_INVALID();
        errno = EDOM;
        return LONG_MIN;
    }
    return (long)rounded;
}

static long long cephyr_llround_d(double value)
{
    double rounded = round(value);

    if (!(rounded >= -9223372036854775808.0 &&
          rounded < 9223372036854775808.0)) {
        CEPHYR_RAISE_INVALID();
        errno = EDOM;
        return LLONG_MIN;
    }
    return (long long)rounded;
}

long lround(double value)
{
    return cephyr_lround_d(value);
}

long lroundf(float value)
{
    return cephyr_lround_d((double)value);
}

long long llround(double value)
{
    return cephyr_llround_d(value);
}

long long llroundf(float value)
{
    return cephyr_llround_d((double)value);
}

long lrint(double value)
{
    return cephyr_lround_d(cephyr_rint_d(value));
}

long lrintf(float value)
{
    return cephyr_lround_d(cephyr_rint_d((double)value));
}

long long llrint(double value)
{
    return cephyr_llround_d(cephyr_rint_d(value));
}

long long llrintf(float value)
{
    return cephyr_llround_d(cephyr_rint_d((double)value));
}

double frexp(double value, int *exponent)
{
    uint64_t bits = cephyr_double_bits(value);
    uint64_t field = (bits >> CEPHYR_D_SHIFT) & UINT64_C(0x7ff);
    uint64_t sign = bits & CEPHYR_D_SIGN;

    if (field == UINT64_C(0x7ff) || value == 0.0) {
        *exponent = 0;
        return value;
    }
    if (field == 0) {
        /* Scale a subnormal by exactly 2^53 so it becomes normal. */
        uint64_t scaled = cephyr_double_bits(
            value * cephyr_double_from_bits(UINT64_C(0x4340000000000000)));
        field = (scaled >> CEPHYR_D_SHIFT) & UINT64_C(0x7ff);
        sign = scaled & CEPHYR_D_SIGN;
        *exponent = (int)field - CEPHYR_D_BIAS - 53 + 1;
        return cephyr_double_from_bits(sign |
                                       ((uint64_t)(CEPHYR_D_BIAS - 1)
                                        << CEPHYR_D_SHIFT) |
                                       (scaled & CEPHYR_D_MANT));
    }
    *exponent = (int)field - (CEPHYR_D_BIAS - 1);
    return cephyr_double_from_bits(sign |
                                   ((uint64_t)(CEPHYR_D_BIAS - 1)
                                    << CEPHYR_D_SHIFT) |
                                   (bits & CEPHYR_D_MANT));
}

float frexpf(float value, int *exponent)
{
    return (float)frexp((double)value, exponent);
}

double scalbn(double value, int exponent)
{
    uint64_t bits = cephyr_double_bits(value);

    if (value == 0.0 || (bits & CEPHYR_D_EXP) == CEPHYR_D_EXP)
        return value;

    if (exponent > 1023) {
        value *= cephyr_double_from_bits(UINT64_C(0x7fe0000000000000));
        exponent -= 1023;
        if (exponent > 1023) {
            value *= cephyr_double_from_bits(UINT64_C(0x7fe0000000000000));
            exponent -= 1023;
            if (exponent > 1023)
                exponent = 1023;
        }
    } else if (exponent < -1022) {
        /* 2^-1022 * 2^53 keeps the scaling exact for subnormal results. */
        value *= cephyr_double_from_bits(UINT64_C(0x0360000000000000));
        exponent += 1022 - 53;
        if (exponent < -1022) {
            value *= cephyr_double_from_bits(UINT64_C(0x0360000000000000));
            exponent += 1022 - 53;
            if (exponent < -1022)
                exponent = -1022;
        }
    }

    value *= cephyr_double_from_bits((uint64_t)(CEPHYR_D_BIAS + exponent)
                                     << CEPHYR_D_SHIFT);
    if (value == 0.0 || (cephyr_double_bits(value) & CEPHYR_D_EXP) ==
                        CEPHYR_D_EXP) {
        errno = ERANGE;
        CEPHYR_RAISE_OVERFLOW();
    }
    return value;
}

float scalbnf(float value, int exponent)
{
    return (float)scalbn((double)value, exponent);
}

double ldexp(double value, int exponent)
{
    return scalbn(value, exponent);
}

float ldexpf(float value, int exponent)
{
    return (float)scalbn((double)value, exponent);
}

int ilogb(double value)
{
    uint64_t bits = cephyr_double_bits(value);
    uint64_t field = (bits >> CEPHYR_D_SHIFT) & UINT64_C(0x7ff);

    if (field == UINT64_C(0x7ff))
        return (bits & CEPHYR_D_MANT) != 0 ? FP_ILOGBNAN : INT_MAX;
    if (field == 0) {
        uint64_t mantissa = bits & CEPHYR_D_MANT;
        int position = 0;

        if (mantissa == 0)
            return FP_ILOGB0;
        while ((mantissa >> 1) != 0) {
            mantissa >>= 1;
            ++position;
        }
        return position - 1074;
    }
    return (int)field - CEPHYR_D_BIAS;
}

int ilogbf(float value)
{
    return ilogb((double)value);
}

double logb(double value)
{
    uint64_t bits = cephyr_double_bits(value);
    uint64_t field = (bits >> CEPHYR_D_SHIFT) & UINT64_C(0x7ff);

    if (field == UINT64_C(0x7ff))
        return (bits & CEPHYR_D_MANT) != 0 ? value
                                           : cephyr_double_from_bits(
                                                 (bits & CEPHYR_D_SIGN) |
                                                 CEPHYR_D_EXP);
    if (value == 0.0) {
        CEPHYR_RAISE_DIVBYZERO();
        errno = ERANGE;
        return cephyr_double_from_bits((bits & CEPHYR_D_SIGN) | CEPHYR_D_EXP);
    }
    return (double)ilogb(value);
}

float logbf(float value)
{
    return (float)logb((double)value);
}

double modf(double value, double *integral)
{
    uint64_t bits = cephyr_double_bits(value);
    uint64_t field = (bits >> CEPHYR_D_SHIFT) & UINT64_C(0x7ff);
    uint64_t sign = bits & CEPHYR_D_SIGN;

    if (field == UINT64_C(0x7ff)) {
        *integral = value;
        if ((bits & CEPHYR_D_MANT) != 0)
            return value;
        return cephyr_double_from_bits(sign);
    }
    if (field >= (uint64_t)CEPHYR_D_BIAS + CEPHYR_D_SHIFT) {
        *integral = value;
        return cephyr_double_from_bits(sign);
    }
    if (field < CEPHYR_D_BIAS) {
        *integral = cephyr_double_from_bits(sign);
        return value;
    }
    *integral = cephyr_double_from_bits(
        bits & ~(CEPHYR_D_MANT >> (field - CEPHYR_D_BIAS)));
    return value - *integral;
}

float modff(float value, float *integral)
{
    double whole;
    float fraction = (float)modf((double)value, &whole);

    *integral = (float)whole;
    return fraction;
}

double nextafter(double from, double to)
{
    uint64_t source = cephyr_double_bits(from);
    uint64_t target = cephyr_double_bits(to);

    if (__cephyr_isnan_d(from))
        return from;
    if (__cephyr_isnan_d(to))
        return to;
    if (source == target)
        return to;
    if (from == 0.0)
        return cephyr_double_from_bits((target & CEPHYR_D_SIGN) | UINT64_C(1));
    if (((source ^ target) & CEPHYR_D_SIGN) != 0)
        return cephyr_double_from_bits(source - 1);
    return cephyr_double_from_bits(source < target ? source + 1 : source - 1);
}

float nextafterf(float from, float to)
{
    uint32_t source = cephyr_float_bits(from);
    uint32_t target = cephyr_float_bits(to);

    if (__cephyr_isnan_f(from))
        return from;
    if (__cephyr_isnan_f(to))
        return to;
    if (source == target)
        return to;
    if (from == 0.0f)
        return cephyr_float_from_bits((target & CEPHYR_F_SIGN) | UINT32_C(1));
    if (((source ^ target) & CEPHYR_F_SIGN) != 0)
        return cephyr_float_from_bits(source - 1);
    return cephyr_float_from_bits(source < target ? source + 1 : source - 1);
}

/* Exact IEEE-754 remainder by repeated significand subtraction.  Both operands
   are normalised to a 53-bit integer significand and a biased exponent, so the
   whole computation is integer arithmetic on exactly the represented value. */
double fmod(double dividend, double divisor)
{
    uint64_t source = cephyr_double_bits(dividend);
    uint64_t other = cephyr_double_bits(divisor);
    uint64_t sign = source & CEPHYR_D_SIGN;
    int source_exponent = (int)((source >> CEPHYR_D_SHIFT) & UINT64_C(0x7ff));
    int other_exponent = (int)((other >> CEPHYR_D_SHIFT) & UINT64_C(0x7ff));
    uint64_t source_mantissa;
    uint64_t other_mantissa;
    uint64_t difference;

    if ((other << 1) == 0 || __cephyr_isnan_d(divisor) ||
        source_exponent == 0x7ff) {
        CEPHYR_RAISE_INVALID();
        errno = EDOM;
        return (dividend * divisor) / (dividend * divisor);
    }
    if ((source << 1) <= (other << 1)) {
        if ((source << 1) == (other << 1))
            return cephyr_double_from_bits(sign);
        return dividend;
    }

    if (source_exponent == 0) {
        source_mantissa = source & CEPHYR_D_MANT;
        source_exponent = 0;
        while ((source_mantissa & (UINT64_C(1) << CEPHYR_D_SHIFT)) == 0) {
            source_mantissa <<= 1;
            --source_exponent;
        }
        ++source_exponent;
    } else {
        source_mantissa = (source & CEPHYR_D_MANT) |
                          (UINT64_C(1) << CEPHYR_D_SHIFT);
    }

    if (other_exponent == 0) {
        other_mantissa = other & CEPHYR_D_MANT;
        other_exponent = 0;
        while ((other_mantissa & (UINT64_C(1) << CEPHYR_D_SHIFT)) == 0) {
            other_mantissa <<= 1;
            --other_exponent;
        }
        ++other_exponent;
    } else {
        other_mantissa = (other & CEPHYR_D_MANT) |
                         (UINT64_C(1) << CEPHYR_D_SHIFT);
    }

    while (source_exponent > other_exponent) {
        difference = source_mantissa - other_mantissa;
        if ((difference >> 63) == 0) {
            if (difference == 0)
                return cephyr_double_from_bits(sign);
            source_mantissa = difference;
        }
        source_mantissa <<= 1;
        --source_exponent;
    }
    difference = source_mantissa - other_mantissa;
    if ((difference >> 63) == 0) {
        if (difference == 0)
            return cephyr_double_from_bits(sign);
        source_mantissa = difference;
    }

    while ((source_mantissa >> CEPHYR_D_SHIFT) == 0) {
        source_mantissa <<= 1;
        --source_exponent;
    }

    if (source_exponent > 0) {
        source_mantissa -= UINT64_C(1) << CEPHYR_D_SHIFT;
        source_mantissa |= (uint64_t)source_exponent << CEPHYR_D_SHIFT;
    } else {
        source_mantissa >>= (unsigned)(1 - source_exponent);
    }
    return cephyr_double_from_bits(source_mantissa | sign);
}

float fmodf(float dividend, float divisor)
{
    return (float)fmod((double)dividend, (double)divisor);
}
