#include "tcl.h"
#include <assert.h>
#include <stdint.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>


#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; \
} } while (0)

static int freed;
static atomic_int threadFreed;
static void FreeCodec(void *clientData) {
    ++*(int *)clientData;
}
static int CopyCodec(void *clientData, const char *src, int len, int flags,
                     Tcl_EncodingState *state, char *dst, int cap,
                     int *read, int *wrote, int *chars) {
    int n = len < cap ? len : cap;
    (void)clientData; (void)flags; (void)state;
    memcpy(dst, src, (size_t)n);
    *read = *wrote = *chars = n;
    return n == len ? TCL_OK : TCL_CONVERT_NOSPACE;
}
static int TestCustom(void) {
    Tcl_EncodingType type = {"xtl-test-codec", CopyCodec, CopyCodec,
                             FreeCodec, &freed, 1};
    Tcl_Encoding a = Tcl_CreateEncoding(&type);
    Tcl_Encoding b = Tcl_GetEncoding(NULL, "xtl-test-codec");
    Tcl_Size read, wrote, chars;
    char out[8];
    CHECK(a && b && a == b);
    CHECK(Tcl_ExternalToUtfEx(NULL, a, "abc", 3, 0, NULL, out, sizeof(out),
                              &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 3 && wrote == 3 && chars == 3 && !memcmp(out, "abc", 4));
    Tcl_Encoding newer = Tcl_CreateEncoding(&type);
    CHECK(newer && newer != a);
    Tcl_FreeEncoding(a);
    CHECK(freed == 0);
    Tcl_FreeEncoding(b);
    CHECK(freed == 1);
    b = Tcl_GetEncoding(NULL, "xtl-test-codec");
    CHECK(b == newer);
    Tcl_FreeEncoding(b);
    Tcl_FreeEncoding(newer);
    CHECK(freed == 2);
    CHECK(!Tcl_GetEncoding(NULL, "xtl-test-codec"));
    return 0;
}

static void ThreadFree(void *data) {
    (void)data;
    atomic_fetch_add(&threadFreed, 1);
}
static void ReentrantFree(void *data) {
    int *called = data;
    Tcl_Encoding enc = Tcl_GetEncoding(NULL, "utf-8");
    if (!enc) abort();
    Tcl_FreeEncoding(enc);
    ++*called;
}
static atomic_int nameWriterDone;
static void *SystemNameWriter(void *unused) {
    (void)unused;
    for (int i = 0; i < 10000; ++i) {
        Tcl_EncodingType type = {i & 1 ? "xtl-name-one" : "xtl-name-two",
                                 CopyCodec, CopyCodec, NULL, NULL, 1};
        Tcl_Encoding enc = Tcl_CreateEncoding(&type);
        if (!enc || Tcl_SetSystemEncoding(NULL, type.encodingName) != TCL_OK) abort();
        Tcl_FreeEncoding(enc);
        if (Tcl_SetSystemEncoding(NULL, "utf-8") != TCL_OK) abort();
    }
    atomic_store(&nameWriterDone, 1);
    return NULL;
}
static int TestSystemNameLifetime(void) {
    int releases = 0;
    Tcl_EncodingType type = {"xtl-borrowed-system-name", CopyCodec, CopyCodec,
                             FreeCodec, &releases, 1};
    Tcl_Encoding enc = Tcl_CreateEncoding(&type);
    CHECK(enc);
    CHECK(Tcl_SetSystemEncoding(NULL, type.encodingName) == TCL_OK);
    Tcl_FreeEncoding(enc);
    const char *borrowed = Tcl_GetEncodingName(NULL);
    CHECK(Tcl_SetSystemEncoding(NULL, "utf-8") == TCL_OK);
    CHECK(releases == 1 && !strcmp(borrowed, type.encodingName));

    pthread_t writer;
    atomic_store(&nameWriterDone, 0);
    CHECK(pthread_create(&writer, NULL, SystemNameWriter, NULL) == 0);
    do {
        const char *name = Tcl_GetEncodingName(NULL);
        if (strcmp(name, "utf-8") && strcmp(name, "xtl-name-one") &&
            strcmp(name, "xtl-name-two")) abort();
    } while (!atomic_load(&nameWriterDone));
    CHECK(pthread_join(writer, NULL) == 0);
    CHECK(!strcmp(borrowed, type.encodingName));
    return 0;
}
static int CountName(Tcl_Interp *ip, const char *name) {
    Tcl_Size count;
    Tcl_Obj **items;
    int found = 0;
    Tcl_GetEncodingNames(ip);
    if (Tcl_ListObjGetElements(ip, Tcl_GetObjResult(ip), &count, &items) != TCL_OK)
        return -1;
    for (Tcl_Size i = 0; i < count; ++i)
        if (!strcmp(Tcl_GetString(items[i]), name)) ++found;
    return found;
}
static int TestEncodingNames(Tcl_Interp *ip) {
    Tcl_EncodingType custom = {"xtl-list-codec", CopyCodec, CopyCodec, NULL, NULL, 1};
    Tcl_EncodingType override = {"utf-8", CopyCodec, CopyCodec, NULL, NULL, 1};
    Tcl_Encoding a = Tcl_CreateEncoding(&custom);
    Tcl_Encoding b = Tcl_CreateEncoding(&override);
    CHECK(a && b);
    CHECK(CountName(ip, "xtl-list-codec") == 1);
    CHECK(CountName(ip, "utf-8") == 1);
    CHECK(CountName(ip, "iso8859-1") == 1);
    Tcl_FreeEncoding(a);
    Tcl_FreeEncoding(b);
    CHECK(CountName(ip, "xtl-list-codec") == 0);
    CHECK(CountName(ip, "utf-8") == 1);
    return 0;
}
static void *RegistryWorker(void *unused) {
    (void)unused;
    Tcl_EncodingType type = {"xtl-thread-codec", CopyCodec, CopyCodec,
                             ThreadFree, NULL, 1};
    for (int i = 0; i < 2000; ++i) {
        Tcl_Encoding own = Tcl_CreateEncoding(&type);
        if (!own) abort();
        Tcl_Encoding current = Tcl_GetEncoding(NULL, "xtl-thread-codec");
        if (current) Tcl_FreeEncoding(current);
        if (Tcl_SetSystemEncoding(NULL, (i & 1) ? "utf-8" : "xtl-system-codec") != TCL_OK) abort();
        char out[8];
        Tcl_Size r, w, c;
        if (Tcl_ExternalToUtfEx(NULL, NULL, "abc", 3, 0, NULL,
                                out, sizeof(out), &r, &w, &c) != TCL_OK ||
            r != 3 || w != 3) abort();
        Tcl_FreeEncoding(own);
    }
    return NULL;
}
static int TestRegistryThreads(void) {
    pthread_t threads[4];
    /* A permanent registration prevents the name disappearing during the test. */
    Tcl_EncodingType type = {"xtl-system-codec", CopyCodec, CopyCodec,
                             ThreadFree, NULL, 1};
    Tcl_Encoding anchor = Tcl_CreateEncoding(&type);
    CHECK(anchor);
    for (int i = 0; i < 4; ++i)
        CHECK(pthread_create(&threads[i], NULL, RegistryWorker, NULL) == 0);
    for (int i = 0; i < 4; ++i)
        CHECK(pthread_join(threads[i], NULL) == 0);
    CHECK(Tcl_SetSystemEncoding(NULL, "utf-8") == TCL_OK);
    Tcl_FreeEncoding(anchor);
    CHECK(atomic_load(&threadFreed) == 8001);
    int called = 0;
    Tcl_EncodingType reentrant = {"xtl-reentrant", CopyCodec, CopyCodec,
                                  ReentrantFree, &called, 1};
    Tcl_Encoding enc = Tcl_CreateEncoding(&reentrant);
    CHECK(enc);
    Tcl_FreeEncoding(enc);
    CHECK(called == 1);
    return 0;
}

static int TestProfiles(Tcl_Encoding utf) {
    char out[32];
    Tcl_Size read, wrote, chars;
    const char modifiedNull[] = "\xc0\x80";
    CHECK(Tcl_ExternalToUtfEx(NULL, utf, modifiedNull, 2, TCL_ENCODING_PROFILE_STRICT,
                              NULL, out, sizeof(out), &read, &wrote, &chars) == TCL_CONVERT_SYNTAX);
    CHECK(read == 0 && wrote == 0 && chars == 0);
    CHECK(Tcl_ExternalToUtfEx(NULL, utf, modifiedNull, 2, TCL_ENCODING_PROFILE_TCL8,
                              NULL, out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 2 && wrote == 2 && chars == 1 && memcmp(out, modifiedNull, 3) == 0);
    CHECK(Tcl_ExternalToUtfEx(NULL, utf, modifiedNull, 2, TCL_ENCODING_PROFILE_REPLACE,
                              NULL, out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 2 && wrote == 3 && chars == 1 && memcmp(out, "\xef\xbf\xbd", 4) == 0);

    const char surrogate[] = "\xed\xa0\x80";
    CHECK(Tcl_UtfToExternalEx(NULL, utf, surrogate, 3, TCL_ENCODING_PROFILE_STRICT,
                              NULL, out, sizeof(out), &read, &wrote, &chars) == TCL_CONVERT_UNKNOWN);
    CHECK(read == 0 && wrote == 0 && chars == 0);
    CHECK(Tcl_UtfToExternalEx(NULL, utf, surrogate, 3, TCL_ENCODING_PROFILE_REPLACE,
                              NULL, out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 3 && wrote == 3 && chars == 1 && memcmp(out, "\xef\xbf\xbd", 4) == 0);
    const char broken[] = "\xe1\x80" "A";
    CHECK(Tcl_UtfToExternalEx(NULL, utf, broken, 3, TCL_ENCODING_PROFILE_STRICT,
                              NULL, out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 3 && wrote == 6 && chars == 3 && memcmp(out, "\xc3\xa1\xe2\x82\xac" "A", 7) == 0);

    Tcl_Encoding unicode = Tcl_GetEncoding(NULL, "unicode");
    const uint16_t pair[] = {0xd83d, 0xde00, 0};
    Tcl_EncodingState state = NULL;
    const char *input = (const char *)pair;
    CHECK(unicode != NULL);
    CHECK(Tcl_ExternalToUtfEx(NULL, unicode, input, 2, TCL_ENCODING_START,
                              &state, out, sizeof(out), &read, &wrote, &chars) == TCL_CONVERT_MULTIBYTE);
    CHECK(read == 0 && wrote == 0 && chars == 0);
    CHECK(Tcl_ExternalToUtfEx(NULL, unicode, input, -1, TCL_ENCODING_END,
                              &state, out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 4 && wrote == 4 && chars == 1 && memcmp(out, "\xf0\x9f\x98\x80", 5) == 0);
    CHECK(Tcl_ExternalToUtfEx(NULL, unicode, input, 2, TCL_ENCODING_PROFILE_STRICT,
                              NULL, out, sizeof(out), &read, &wrote, &chars) == TCL_CONVERT_SYNTAX);
    CHECK(Tcl_ExternalToUtfEx(NULL, unicode, input + 2, 2, TCL_ENCODING_PROFILE_REPLACE,
                              NULL, out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 2 && wrote == 3 && chars == 1 && memcmp(out, "\xef\xbf\xbd", 4) == 0);
    Tcl_DString ds;
    CHECK(Tcl_UtfToExternalDStringEx(NULL, unicode, "\xf0\x9f\x98\x80", -1, TCL_ENCODING_PROFILE_STRICT,
                                    &ds, NULL) == TCL_OK);
    CHECK(Tcl_DStringLength(&ds) == 4 && memcmp(Tcl_DStringValue(&ds), pair, sizeof(pair)) == 0);
    Tcl_DStringFree(&ds);
    Tcl_FreeEncoding(unicode);
    return 0;
}

static int TestAscii(void) {
    Tcl_Encoding ascii = Tcl_GetEncoding(NULL, "ascii");
    Tcl_Size read, wrote, chars;
    char out[16];
    CHECK(ascii);
    CHECK(Tcl_ExternalToUtfEx(NULL, ascii, "\x80", 1, 0, NULL, out, sizeof(out),
                              &read, &wrote, &chars) == TCL_CONVERT_SYNTAX);
    CHECK(read == 0 && wrote == 0 && chars == 0);
    CHECK(Tcl_ExternalToUtfEx(NULL, ascii, "\x80", 1, TCL_ENCODING_PROFILE_REPLACE,
                              NULL, out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 1 && wrote == 3 && !memcmp(out, "\xef\xbf\xbd", 4));
    CHECK(Tcl_ExternalToUtfEx(NULL, ascii, "\x80", 1, TCL_ENCODING_PROFILE_TCL8,
                              NULL, out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 1 && wrote == 3 && !memcmp(out, "\xe2\x82\xac", 4));
    CHECK(Tcl_UtfToExternalEx(NULL, ascii, "\xc3\xa9", 2, TCL_ENCODING_PROFILE_REPLACE,
                              NULL, out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 2 && wrote == 1 && !memcmp(out, "?", 2));
    Tcl_FreeEncoding(ascii);
    return 0;
}

static int TestCommand(Tcl_Interp *ip) {
    CHECK(Tcl_Eval(ip, "encoding profiles") == TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip), "replace strict tcl8"));
    CHECK(Tcl_Eval(ip, "binary encode hex [encoding convertto iso8859-1 café]") == TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip), "636166e9"));
    CHECK(Tcl_Eval(ip, "set x [encoding convertfrom -failindex ix ascii [binary decode hex 4180]]; list $x $ix") == TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip), "A 1"));
    CHECK(Tcl_Eval(ip, "encoding convertfrom ascii [binary decode hex 80]") == TCL_ERROR);
    CHECK(Tcl_Eval(ip, "encoding dirs") == TCL_OK);
    CHECK(Tcl_Eval(ip, "encoding dirs {{path with spaces} missing}") == TCL_OK);
    CHECK(Tcl_Eval(ip, "encoding dirs \"\\{invalid\"") == TCL_ERROR);
    CHECK(Tcl_Eval(ip, "encoding dirs") == TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip), "{path with spaces} missing"));
    return 0;
}

static int SetDirs(const char *first, const char *second) {
    Tcl_Obj *paths[2] = {Tcl_NewStringObj(first, -1), NULL};
    if (second) paths[1] = Tcl_NewStringObj(second, -1);
    Tcl_Obj *list = Tcl_NewListObj(second ? 2 : 1, paths);
    Tcl_IncrRefCount(list);
    int rc = Tcl_SetEncodingSearchPath(list);
    Tcl_DecrRefCount(list);
    return rc;
}

static void WritePage(FILE *file, int page, int index, int cp) {
    fprintf(file, "%02X\n", page);
    for (int i = 0; i < 256; ++i)
        fprintf(file, "%04X%s", i == index ? cp : 0, (i % 16 == 15) ? "\n" : "");
}

static int TestFileCodecs(Tcl_Interp *ip) {
    char tmp[] = "/tmp/xtl-encoding-XXXXXX";
    char first[128], path[192];
    CHECK(mkdtemp(tmp) != NULL);
    snprintf(first, sizeof(first), "%s/first path", tmp);
    CHECK(mkdir(first, 0700) == 0);

    snprintf(path, sizeof(path), "%s/xtl-single.enc", first);
    FILE *file = fopen(path, "w");
    CHECK(file);
    fputs("# mapping\nS\n003F 0 1\n", file);
    WritePage(file, 0, 0xef, 0x3042);
    fputs("R\n00EF 3041\n", file);
    CHECK(fclose(file) == 0);

    snprintf(path, sizeof(path), "%s/xtl-single.enc", tmp);
    file = fopen(path, "w");
    CHECK(file);
    fputs("# lower priority\nS\n003F 0 1\n", file);
    WritePage(file, 0, 0xef, 0x3048);
    CHECK(fclose(file) == 0);

    snprintf(path, sizeof(path), "%s/xtl-double.enc", tmp);
    file = fopen(path, "w");
    CHECK(file);
    fputs("D\n213F 0 1\n", file);
    WritePage(file, 0x21, 0x24, 0x3044);
    CHECK(fclose(file) == 0);

    snprintf(path, sizeof(path), "%s/xtl-mixed.enc", tmp);
    file = fopen(path, "w");
    CHECK(file);
    fputs("M\n003F 0 2\n", file);
    WritePage(file, 0, 0x41, 'A');
    WritePage(file, 0xa2, 0xa4, 0x3046);
    CHECK(fclose(file) == 0);

    snprintf(path, sizeof(path), "%s/xtl-escape.enc", tmp);
    file = fopen(path, "w");
    CHECK(file);
    fputs("# Escape mapping with S, D and M dependencies\nE\nname xtl-escape\n"
          "init <\nfinal >\nascii \\x1b(B\nxtl-single \\x1b(S\n"
          "xtl-double \\x1b(D\nxtl-mixed \\x1b(M\n", file);
    CHECK(fclose(file) == 0);

    snprintf(path, sizeof(path), "%s/xtl-malformed.enc", tmp);
    file = fopen(path, "w");
    CHECK(file);
    fputs("S\n003F 0 1\n00\n1234\n", file);
    CHECK(fclose(file) == 0);

    CHECK(SetDirs(first, tmp) == TCL_OK);
    CHECK(CountName(ip, "xtl-single") == 1 && CountName(ip, "xtl-malformed") == 1);
    CHECK(!Tcl_GetEncoding(ip, "xtl-malformed"));
    CHECK(!strcmp(Tcl_GetStringResult(ip), "invalid encoding file \"xtl-malformed\""));
    CHECK(!Tcl_GetEncoding(ip, "first path/xtl-single"));

    Tcl_Encoding enc = Tcl_GetEncoding(ip, "xtl-escape");
    Tcl_Encoding single = Tcl_GetEncoding(ip, "xtl-single");
    Tcl_Encoding wide = Tcl_GetEncoding(ip, "xtl-double");
    CHECK(enc && single && wide && Tcl_GetEncodingNulLength(wide) == 2);
    Tcl_Obj *name = Tcl_NewStringObj("xtl-single", -1);
    Tcl_IncrRefCount(name);
    Tcl_Encoding again;
    CHECK(Tcl_GetEncodingFromObj(ip, name, &again) == TCL_OK && again == single);
    Tcl_FreeEncoding(again);
    Tcl_Obj *duplicate = Tcl_DuplicateObj(name);
    Tcl_IncrRefCount(duplicate);
    Tcl_DecrRefCount(name);
    /* A live encoding and its dependencies remain usable after the search path changes. */
    CHECK(SetDirs(tmp, NULL) == TCL_OK);
    again = Tcl_GetEncoding(ip, "xtl-single");
    CHECK(again == single);
    Tcl_FreeEncoding(again);
    Tcl_Size read, wrote, chars;
    Tcl_EncodingState state = NULL;
    char out[64];
    CHECK(Tcl_ExternalToUtfEx(ip, enc, "<\x1b(D!", 5, TCL_ENCODING_START,
                              &state, out, sizeof(out), &read, &wrote, &chars) == TCL_CONVERT_MULTIBYTE);
    CHECK(read == 4 && wrote == 0 && chars == 0);
    CHECK(Tcl_ExternalToUtfEx(ip, enc, "!\x24\x1b(", 4, 0, &state, out,
                              sizeof(out), &read, &wrote, &chars) == TCL_CONVERT_MULTIBYTE);
    CHECK(read == 2 && wrote == 3 && chars == 1 && !memcmp(out, "い", 4));
    CHECK(Tcl_ExternalToUtfEx(ip, enc, "\x1b(M\xa2\xa4\x1b(S\xef>", 10, TCL_ENCODING_END,
                             &state, out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 10 && wrote == 6 && chars == 2 && !memcmp(out, "うあ", 7));

    /* The shift can be written before there is room for the character. */
    CHECK(Tcl_UtfToExternalEx(ip, enc, "い", 3, TCL_ENCODING_START, &state,
                              out, 5, &read, &wrote, &chars) == TCL_CONVERT_NOSPACE);
    CHECK(read == 0 && wrote == 4 && chars == 0 && !memcmp(out, "<\x1b(D", 5));
    CHECK(Tcl_UtfToExternalEx(ip, enc, "い", 3, TCL_ENCODING_END, &state,
                              out, 4, &read, &wrote, &chars) == TCL_CONVERT_NOSPACE);
    CHECK(read == 3 && wrote == 2 && chars == 1 && !memcmp(out, "!$", 3));
    CHECK(Tcl_UtfToExternalEx(ip, enc, "", 0, TCL_ENCODING_END, &state,
                              out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 0 && wrote == 4 && chars == 0 && !memcmp(out, "\x1b(B>", 5));

    char text[900];
    for (size_t i = 0; i < sizeof(text); i += 3) memcpy(text + i, "い", 3);
    Tcl_DString encoded, decoded;
    CHECK(Tcl_UtfToExternalDStringEx(ip, enc, text, sizeof(text), 0, &encoded, NULL) == TCL_OK);
    CHECK(Tcl_DStringLength(&encoded) == 608);
    CHECK(!memcmp(Tcl_DStringValue(&encoded), "<\x1b(D", 4));
    CHECK(!memcmp(Tcl_DStringValue(&encoded) + 604, "\x1b(B>", 5));
    CHECK(Tcl_ExternalToUtfDStringEx(ip, enc, Tcl_DStringValue(&encoded),
          Tcl_DStringLength(&encoded), 0, &decoded, NULL) == TCL_OK);
    CHECK(Tcl_DStringLength(&decoded) == sizeof(text) &&
          !memcmp(Tcl_DStringValue(&decoded), text, sizeof(text)));
    Tcl_DStringFree(&decoded);
    Tcl_DStringFree(&encoded);

    CHECK(Tcl_Eval(ip, "binary encode hex [encoding convertto -failindex i xtl-escape あ😹]") == TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip), "3c1b2853ef"));
    CHECK(Tcl_Eval(ip, "set i") == TCL_OK && !strcmp(Tcl_GetStringResult(ip), "3"));
    CHECK(Tcl_ExternalToUtfEx(ip, single, "\x80", 1, TCL_ENCODING_PROFILE_REPLACE, NULL,
                              out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 1 && wrote == 3 && !memcmp(out, "\xef\xbf\xbd", 4));
    CHECK(Tcl_ExternalToUtfEx(ip, single, "\x80", 1, TCL_ENCODING_PROFILE_TCL8, NULL,
                              out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 1 && wrote == 3 && !memcmp(out, "\xe2\x82\xac", 4));
    CHECK(Tcl_UtfToExternalEx(ip, single, "ぁ", 3, 0, NULL,
                              out, sizeof(out), &read, &wrote, &chars) == TCL_OK);
    CHECK(read == 3 && wrote == 1 && (unsigned char)out[0] == 0xef);
    Tcl_FreeEncoding(wide);
    Tcl_FreeEncoding(enc);
    Tcl_FreeEncoding(single);
    CHECK(Tcl_GetEncodingFromObj(ip, duplicate, &again) == TCL_OK && again == single);
    Tcl_FreeEncoding(again);
    Tcl_DecrRefCount(duplicate);
    single = Tcl_GetEncoding(ip, "xtl-single");
    CHECK(single && Tcl_ExternalToUtfEx(ip, single, "\xef", 1, 0, NULL,
            out, sizeof(out), NULL, NULL, NULL) == TCL_OK && !strcmp(out, "え"));
    Tcl_FreeEncoding(single);

    static const char *const files[] = {
        "xtl-single.enc", "xtl-double.enc", "xtl-mixed.enc", "xtl-escape.enc", "xtl-malformed.enc"
    };
    for (size_t i = 0; i < sizeof(files) / sizeof(*files); ++i) {
        snprintf(path, sizeof(path), "%s/%s", tmp, files[i]);
        CHECK(unlink(path) == 0);
    }
    snprintf(path, sizeof(path), "%s/xtl-single.enc", first);
    CHECK(unlink(path) == 0 && rmdir(first) == 0 && rmdir(tmp) == 0);
    return 0;
}

static int TestRealFiles(Tcl_Interp *ip) {
    const char *dir = getenv("XTL_TEST_ENCODING_DIR");
    if (!dir || !*dir) return 0;
    CHECK(SetDirs(dir, NULL) == TCL_OK);
    CHECK(Tcl_Eval(ip, "binary encode hex [encoding convertto iso2022-jp {AあB}]") == TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip), "411b244224221b284242"));
    CHECK(Tcl_Eval(ip, "binary encode hex [encoding convertto iso2022-kr {가A}]") == TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip), "1b2429430e30210f41"));
    CHECK(Tcl_Eval(ip, "encoding convertfrom -profile replace iso2022-jp [binary decode hex 1b244224]") == TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip), "\xef\xbf\xbd"));
    CHECK(Tcl_Eval(ip, "binary encode hex [encoding convertto shiftjis 乎]") == TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip), "8cc1"));
    CHECK(Tcl_Eval(ip, "binary encode hex [encoding convertto cp932 ～]") == TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip), "8160"));
    return 0;
}

int main(void) {
    Tcl_Interp *ip = Tcl_CreateInterp();
    CHECK(ip != NULL);
    Tcl_Encoding utf = Tcl_GetEncoding(NULL, "utf-8");
    Tcl_Encoding latin = Tcl_GetEncoding(NULL, "iso8859-1");
    Tcl_EncodingState state = NULL;
    Tcl_Size read, wrote, chars;
    char out[32];
    int rc;
    const char bytes[] = {0, (char)0xf0, (char)0x9f, (char)0x98,
                          (char)0x80, (char)0xff};
    assert(utf && latin);
    rc = Tcl_ExternalToUtfEx(NULL, utf, bytes, 6, 0, NULL,
                             out, sizeof(out), &read, &wrote, &chars);
    assert(rc == TCL_CONVERT_SYNTAX && read == 5 && wrote == 6 && chars == 2);
    assert(!memcmp(out, "\xc0\x80\xf0\x9f\x98\x80", 6));
    rc = Tcl_ExternalToUtfEx(NULL, utf, bytes+1, 2, TCL_ENCODING_START,
                             &state, out, sizeof(out), &read, &wrote, &chars);
    assert(rc == TCL_CONVERT_MULTIBYTE && read == 0 && wrote == 0);
    rc = Tcl_ExternalToUtfEx(NULL, utf, bytes, 6, TCL_ENCODING_PROFILE_REPLACE,
                             NULL, out, sizeof(out), &read, &wrote, &chars);
    assert(rc == TCL_OK && read == 6 && wrote == 9 && chars == 3);
    rc = Tcl_ExternalToUtfEx(NULL, latin, bytes, 6, 0, NULL,
                             out, sizeof(out), &read, &wrote, &chars);
    assert(rc == TCL_OK && read == 6 && wrote == 12 && chars == 6);
    rc = Tcl_ExternalToUtfEx(NULL, utf, bytes, 6, 0, NULL,
                             out, 1, &read, &wrote, &chars);
    assert(rc == TCL_CONVERT_NOSPACE && read == 0 && wrote == 0);
    chars = 1;
    rc = Tcl_ExternalToUtfEx(NULL, latin, "ab", 2, TCL_ENCODING_CHAR_LIMIT,
                             NULL, out, sizeof(out), &read, &wrote, &chars);
    assert(rc == TCL_OK && read == 1 && wrote == 1 && chars == 1);
    assert(Tcl_GetEncoding(NULL, "no-such-encoding") == NULL);
    int status = TestProfiles(utf);
    if (!status) status = TestAscii();
    if (!status) status = TestCustom();
    if (!status) status = TestRegistryThreads();
    if (!status) status = TestSystemNameLifetime();
    if (!status) status = TestEncodingNames(ip);
    if (!status) status = TestCommand(ip);
    if (!status) status = TestFileCodecs(ip);
    if (!status) status = TestRealFiles(ip);
    Tcl_FreeEncoding(utf);
    Tcl_FreeEncoding(latin);
    Tcl_DeleteInterp(ip);
    return status;
}
