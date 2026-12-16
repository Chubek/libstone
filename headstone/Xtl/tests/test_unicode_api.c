#include "tcl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; \
} } while (0)

static int TestNormalization(void) {
    const struct {
        Tcl_UnicodeNormalizationForm form;
        const char *src;
        const char *expected;
    } cases[] = {
        {TCL_NFC, "e\xcc\x81", "\xc3\xa9"},
        {TCL_NFD, "\xc3\xa9", "e\xcc\x81"},
        {TCL_NFKC, "\xef\xac\x81" "e\xcc\x81", "fi\xc3\xa9"},
        {TCL_NFKD, "\xef\xac\x81\xc3\xa9", "fie\xcc\x81"},
        {TCL_NFC, "\xe1\x84\x80\xe1\x85\xa1", "\xea\xb0\x80"},
        {TCL_NFD, "x\xcc\x81\xcc\xa3", "x\xcc\xa3\xcc\x81"},
        {TCL_NFC, "", ""},
    };
    Tcl_Interp *ip = Tcl_CreateInterp();
    CHECK(ip != NULL);
    for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); i++) {
        Tcl_DString ds;
        CHECK(Tcl_UtfToNormalizedDString(ip, cases[i].src, -1, cases[i].form,
                                          TCL_ENCODING_PROFILE_STRICT, &ds) == TCL_OK);
        Tcl_Size length = (Tcl_Size)strlen(cases[i].expected);
        CHECK(Tcl_DStringLength(&ds) == length);
        CHECK(memcmp(Tcl_DStringValue(&ds), cases[i].expected, (size_t)length + 1) == 0);
        Tcl_DStringFree(&ds);

        char buffer[32];
        Tcl_Size wrote = -1;
        memset(buffer, '!', sizeof(buffer));
        CHECK(Tcl_UtfToNormalized(ip, cases[i].src, -1, cases[i].form,
                                   TCL_ENCODING_PROFILE_STRICT, buffer, length + 1, &wrote) == TCL_OK);
        CHECK(wrote == length && memcmp(buffer, cases[i].expected, (size_t)length + 1) == 0);
        CHECK(buffer[length + 1] == '!');
    }

    const char withNul[] = {'e', (char)0xcc, (char)0x81, 0, 'x'};
    char buffer[8];
    Tcl_Size wrote = -1;
    CHECK(Tcl_UtfToNormalized(ip, withNul, sizeof(withNul), TCL_NFC,
                               TCL_ENCODING_PROFILE_STRICT, buffer, 6, &wrote) == TCL_OK);
    CHECK(wrote == 5 && memcmp(buffer, "\xc3\xa9\xc0\x80x", 6) == 0);
    buffer[5] = '!';
    wrote = -1;
    CHECK(Tcl_UtfToNormalized(ip, withNul, sizeof(withNul), TCL_NFC,
                               TCL_ENCODING_PROFILE_STRICT, buffer, 5, &wrote) == TCL_CONVERT_NOSPACE);
    CHECK(wrote == -1 && buffer[5] == '!');
    CHECK(strstr(Tcl_GetStringResult(ip), "too small"));

    Tcl_DString ds;
    const char surrogate[] = "\xed\xa0\x80";
    CHECK(Tcl_UtfToNormalizedDString(ip, surrogate, -1, TCL_NFC,
                                      TCL_ENCODING_PROFILE_STRICT, &ds) == TCL_ERROR);
    CHECK(Tcl_DStringLength(&ds) == 0 && Tcl_GetStringResult(ip)[0]);
    Tcl_DStringFree(&ds);
    CHECK(Tcl_UtfToNormalizedDString(ip, surrogate, -1, TCL_NFC,
                                      TCL_ENCODING_PROFILE_REPLACE, &ds) == TCL_OK);
    CHECK(Tcl_DStringLength(&ds) == 3 && memcmp(Tcl_DStringValue(&ds), "\xef\xbf\xbd", 4) == 0);
    Tcl_DStringFree(&ds);

    CHECK(Tcl_UtfToNormalized(ip, "x", -1, (Tcl_UnicodeNormalizationForm)99,
                               TCL_ENCODING_PROFILE_STRICT, buffer, sizeof(buffer), &wrote) == TCL_ERROR);
    CHECK(wrote == -1 && strstr(Tcl_GetStringResult(ip), "normalization form"));
    CHECK(Tcl_UtfToNormalizedDString(ip, "x", -1, TCL_NFC,
                                      TCL_ENCODING_PROFILE_TCL8, &ds) == TCL_ERROR);
    CHECK(Tcl_DStringLength(&ds) == 0 && strstr(Tcl_GetStringResult(ip), "encoding profile"));
    Tcl_DStringFree(&ds);
    Tcl_DeleteInterp(ip);
    return 0;
}

int main(void) {
    const char smile[] = "\xf0\x9f\x98\x80";
    unsigned short hi = 0;
    CHECK(Tcl_UtfToChar16(smile, &hi) == 1 && hi == 0xd83d);
    unsigned short lo = hi;
    CHECK(Tcl_UtfToChar16(smile + 1, &lo) == 3 && lo == 0xde00);
    unsigned short unit = 0;
    CHECK(Tcl_UtfToChar16(smile + 1, &unit) == 1 && unit == 0x0178);
    const char lastScalar[] = "\xf4\x8f\xbf\xbf";
    CHECK(Tcl_UtfToChar16(lastScalar, &unit) == 1 && unit == 0xdbff);
    CHECK(Tcl_UtfToChar16(lastScalar + 1, &unit) == 3 && unit == 0xdfff);
    Tcl_DString ds;
    Tcl_DStringInit(&ds);
    const unsigned short *units = Tcl_UtfToChar16DString(smile, 4, &ds);
    assert(Tcl_DStringLength(&ds) == 4);
    assert(units[0] == hi && units[1] == lo && units[2] == 0);
    Tcl_DStringFree(&ds);
    unsigned short input[] = {hi, lo, 0};
    Tcl_DStringInit(&ds);
    assert(!memcmp(Tcl_Char16ToUtfDString(input, -1, &ds), smile, 4));
    assert(Tcl_DStringLength(&ds) == 4);
    Tcl_DStringFree(&ds);
    char text[] = "hELLO";
    assert(Tcl_UtfToTitle(text) == 5 && !strcmp(text, "Hello"));
    assert(Tcl_UniCharIsAlpha('A') && Tcl_UniCharIsWordChar('_'));
    assert(Tcl_UniCharToUpper('a') == 'A');
    return TestNormalization();
}
