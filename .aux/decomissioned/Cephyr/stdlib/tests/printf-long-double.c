/* C11 7.21.6.1 and 7.29.2.1: long double formatted output.
   Run against the bundled runtime using an ABI-compatible external compiler. */
#include <assert.h>
#include <fenv.h>
#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static void roundtrip(long double value)
{
    char text[128], *end;
    assert(snprintf(text, sizeof text, "%.*Le", LDBL_DECIMAL_DIG - 1, value) > 0);
    assert(strtold(text, &end) == value && *end == '\0');
    assert(snprintf(text, sizeof text, "%La", value) > 0);
    assert(strtold(text, &end) == value && *end == '\0');
}

int main(void)
{
    char text[128];
    wchar_t wide[128];
    roundtrip(1.0L + LDBL_EPSILON);
    roundtrip(LDBL_MIN);
    roundtrip(LDBL_TRUE_MIN);
    roundtrip(-LDBL_MAX);

    const char *mixed = "%d|%#.1La|%.1LF|%g|%d";
    assert(snprintf(text, sizeof text, mixed, 17, 1.5L, 2.25L, 3.5, 23) == 22);
    assert(strcmp(text, "17|0x1.8p+0|2.2|3.5|23") == 0);
    assert(swprintf(wide, 128, L"%.3Lg/%+LE", 1.25L, 2.0L) == 18);
    assert(wcscmp(wide, L"1.25/+2.000000E+00") == 0);
    assert(snprintf(text, sizeof text, "%La|%LF|%LG",
                    -0.0L, __builtin_huge_vall(), __builtin_nanl("")) == 15);
    assert(strcmp(text, "-0x0p+0|INF|NAN") == 0);
    assert(snprintf(text, 4, "%Lf", 1.0L) == 8 && strcmp(text, "1.0") == 0);

    if (fesetround(FE_UPWARD) == 0) {
        assert(snprintf(text, sizeof text, "%.1Lf", 2.25L) == 3 && strcmp(text, "2.3") == 0);
        assert(snprintf(text, sizeof text, "%.0La", 1.25L) == 6 && strcmp(text, "0x2p+0") == 0);
        assert(swprintf(wide, 128, L"%.1Lf", -2.25L) == 4 && wcscmp(wide, L"-2.2") == 0);
        assert(fesetround(FE_TONEAREST) == 0);
    }
    return 0;
}
