#include "tclTomMath.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

static void lists(Tcl_Interp *ip) {
    Tcl_Obj *word = Tcl_NewStringObj("#tag; {x}\n", -1);
    Tcl_Obj *list = Tcl_NewListObj(1, &word);
    Tcl_IncrRefCount(list);
    Tcl_Obj **elements;
    Tcl_Size length;
    CHECK(Tcl_ListObjGetElements(ip, list, &length, &elements) == TCL_OK);
    CHECK(length == 1 && elements[0] == word);
    CHECK(strcmp(Tcl_GetString(list), "{#tag; {x}\n}") == 0);

    Tcl_Obj *copy = Tcl_DuplicateObj(list);
    Tcl_Obj *number = Tcl_NewIntObj(12);
    CHECK(Tcl_ListObjAppendElement(ip, copy, number) == TCL_OK);
    CHECK(Tcl_ListObjLength(ip, list, &length) == TCL_OK && length == 1);
    CHECK(Tcl_ListObjAppendList(ip, copy, copy) == TCL_OK);
    CHECK(Tcl_ListObjLength(ip, copy, &length) == TCL_OK && length == 4);
    Tcl_Obj *reversed;
    CHECK(Tcl_ListObjReverse(ip, copy, &reversed) == TCL_OK);
    Tcl_Obj *item;
    CHECK(Tcl_ListObjIndex(ip, reversed, 0, &item) == TCL_OK && item == number);
    CHECK(Tcl_ListObjIndex(ip, reversed, -1, &item) == TCL_OK && item == NULL);
    Tcl_BounceRefCount(reversed);
    Tcl_BounceRefCount(copy);
    Tcl_DecrRefCount(list);

    const char **argv;
    CHECK(Tcl_SplitList(ip, "{bad}extra", &length, &argv) == TCL_ERROR);
    CHECK(strstr(Tcl_GetStringResult(ip), "non-space") != NULL);
    CHECK(Tcl_SplitList(ip, "\"a\\n\\u00e9\" b\\ c {}", &length, &argv) == TCL_OK);
    CHECK(length == 3 && !strcmp(argv[0], "a\n\xc3\xa9"));
    CHECK(!strcmp(argv[1], "b c") && !strcmp(argv[2], "") && argv[3] == NULL);
    char *merged = Tcl_Merge(length, argv);
    Tcl_Free((void *)argv);
    CHECK(Tcl_SplitList(ip, merged, &length, &argv) == TCL_OK && length == 3);
    Tcl_Free((void *)argv);
    Tcl_Free(merged);
}

static void dicts(Tcl_Interp *ip) {
    Tcl_Obj *dict = Tcl_NewStringObj("one old two value one new", -1);
    Tcl_IncrRefCount(dict);
    Tcl_Size size;
    CHECK(Tcl_DictObjSize(ip, dict, &size) == TCL_OK && size == 2);
    Tcl_Obj *key, *value;
    Tcl_DictSearch search;
    int done;
    CHECK(Tcl_DictObjFirst(ip, dict, &search, &key, &value, &done) == TCL_OK && !done);
    CHECK(!strcmp(Tcl_GetString(key), "one") && !strcmp(Tcl_GetString(value), "new"));

    Tcl_Obj *path[] = {Tcl_NewStringObj("nested", -1), Tcl_NewStringObj("key", -1)};
    Tcl_Obj *stored = Tcl_NewIntObj(42);
    CHECK(Tcl_DictObjPutKeyList(ip, dict, 2, path, stored) == TCL_OK);
    CHECK(Tcl_DictObjGet(ip, dict, path[0], &value) == TCL_OK && value);
    CHECK(Tcl_DictObjGet(ip, value, path[1], &value) == TCL_OK && value == stored);
    Tcl_DictObjNext(&search, &key, &value, &done);
    CHECK(!done && !strcmp(Tcl_GetString(key), "two"));
    Tcl_DictObjDone(&search);

    Tcl_Obj *copy = Tcl_DuplicateObj(dict);
    CHECK(Tcl_DictObjRemoveKeyList(ip, copy, 2, path) == TCL_OK);
    CHECK(Tcl_DictObjGet(ip, copy, path[0], &value) == TCL_OK && value);
    CHECK(Tcl_DictObjSize(ip, value, &size) == TCL_OK && size == 0);
    CHECK(Tcl_DictObjGet(ip, dict, path[0], &value) == TCL_OK && value);
    CHECK(Tcl_DictObjSize(ip, value, &size) == TCL_OK && size == 1);
    Tcl_BounceRefCount(copy);
    Tcl_DecrRefCount(dict);
}

static void strings(Tcl_Interp *ip) {
    Tcl_UniChar codepoints[] = {'A', 0, 0x1f642, 0xe9};
    Tcl_Obj *text = Tcl_NewUnicodeObj(codepoints, 4);
    Tcl_Size length;
    CHECK(Tcl_GetCharLength(text) == 4);
    CHECK(Tcl_GetUniChar(text, 2) == 0x1f642);
    CHECK(!memcmp(Tcl_GetUnicodeFromObj(text, &length), codepoints, sizeof(codepoints)) && length == 4);
    Tcl_Obj *range = Tcl_GetRange(text, 2, -1);
    CHECK(!strcmp(Tcl_GetString(range), "\xf0\x9f\x99\x82\xc3\xa9"));
    CHECK(Tcl_GetBytesFromObj(ip, text, &length) == NULL);
    Tcl_BounceRefCount(range);
    Tcl_BounceRefCount(text);

    const unsigned char initial[] = {'A', 0, 0xff};
    Tcl_Obj *binary = Tcl_NewByteArrayObj(initial, 3);
    CHECK(!Tcl_HasStringRep(binary));
    CHECK(!memcmp(Tcl_GetBytesFromObj(ip, binary, &length), initial, 3) && length == 3);
    CHECK(!memcmp(Tcl_GetStringFromObj(binary, &length), "A\xc0\x80\xc3\xbf", 5) && length == 5);
    unsigned char *bytes = Tcl_SetByteArrayLength(binary, 4);
    CHECK(bytes);
    bytes[3] = 'Z';
    Tcl_SetObjResult(ip, binary);
    CHECK(!memcmp(Tcl_GetStringResult(ip), "A\xc0\x80\xc3\xbfZ", 7));
    Tcl_ResetResult(ip);

    Tcl_Obj *modified = Tcl_NewByteArrayObj(initial, 3);
    bytes = Tcl_SetByteArrayLength(modified, 4);
    CHECK(bytes);
    bytes[3] = 'Z';
    CHECK(Tcl_SetVar2Ex(ip, "modified", NULL, modified, TCL_LEAVE_ERR_MSG) == modified);
    CHECK(Tcl_Eval(ip, "string index $modified end") == TCL_OK);
    CHECK(!strcmp(Tcl_GetStringResult(ip), "Z"));

    CHECK(Tcl_StringMatch("\xf0\x9f\x99\x82", "?"));
    CHECK(Tcl_StringCaseMatch("\xc3\x89", "\xc3\xa9", TCL_MATCH_NOCASE));
    CHECK(!Tcl_StringMatch("a", "[!a-z]x"));

    Tcl_DString utf, unicode;
    Tcl_DStringInit(&utf);
    Tcl_DStringInit(&unicode);
    Tcl_DStringAppend(&utf, "prefix ", -1);
    char *suffix = Tcl_UniCharToUtfDString(codepoints, 4, &utf);
    CHECK(Tcl_NumUtfChars(suffix, -1) == 4);
    Tcl_UniChar *roundtrip = Tcl_UtfToUniCharDString(suffix, -1, &unicode);
    CHECK(!memcmp(roundtrip, codepoints, sizeof(codepoints)) && roundtrip[4] == 0);
    CHECK(Tcl_UtfPrev(suffix + 7, suffix) == suffix + 3);
    Tcl_DStringFree(&unicode);
    Tcl_DStringFree(&utf);
}

static void numbers(Tcl_Interp *ip) {
    Tcl_WideInt wide;
    Tcl_WideUInt unsignedWide;
    Tcl_Obj *value = Tcl_NewStringObj(" +0x1_f ", -1);
    CHECK(Tcl_GetWideIntFromObj(ip, value, &wide) == TCL_OK && wide == 31);
    Tcl_SetWideUIntObj(value, ULLONG_MAX);
    CHECK(Tcl_GetWideUIntFromObj(ip, value, &unsignedWide) == TCL_OK && unsignedWide == ULLONG_MAX);
    CHECK(Tcl_GetWideIntFromObj(ip, value, &wide) == TCL_ERROR && wide == 31);
    Tcl_SetStringObj(value, "123456789012345678901234567890", -1);
    void *internal;
    int type;
    CHECK(Tcl_GetNumberFromObj(ip, value, &internal, &type) == TCL_OK && type == TCL_NUMBER_BIG);
    mp_int big;
    CHECK(Tcl_GetBignumFromObj(ip, value, &big) == TCL_OK && mp_cmp(&big, internal) == MP_EQ);
    Tcl_Obj *copy = Tcl_NewBignumObj(&big);
    CHECK(!strcmp(Tcl_GetString(copy), Tcl_GetString(value)));
    Tcl_BounceRefCount(copy);
    Tcl_SetDoubleObj(value, NAN);
    double d = 0;
    CHECK(Tcl_GetNumberFromObj(ip, value, &internal, &type) == TCL_OK && type == TCL_NUMBER_NAN);
    CHECK(Tcl_GetDoubleFromObj(ip, value, &d) == TCL_ERROR && d == 0);
    Tcl_SetDoubleObj(value, 0.1);
    CHECK(!strcmp(Tcl_GetString(value), "0.1"));
    Tcl_SetStringObj(value, "Tr", 2);
    int boolean = 0;
    CHECK(Tcl_GetBooleanFromObj(ip, value, &boolean) == TCL_OK && boolean == 1);
    Tcl_SetStringObj(value, "end--2", -1);
    Tcl_Size index;
    CHECK(Tcl_GetIntForIndex(ip, value, 5, &index) == TCL_OK && index == 7);
    Tcl_BounceRefCount(value);

    static const char *keywords[] = {"first", "second", "send", NULL};
    value = Tcl_NewStringObj("se", 2);
    int selected = -1;
    CHECK(Tcl_GetIndexFromObj(ip, value, keywords, "option", 0, &selected) == TCL_ERROR);
    CHECK(strstr(Tcl_GetStringResult(ip), "ambiguous option") != NULL);
    Tcl_SetStringObj(value, "fir", 3);
    CHECK(Tcl_GetIndexFromObj(ip, value, keywords, "option", 0, &selected) == TCL_OK && selected == 0);
    Tcl_BounceRefCount(value);
}

static Tcl_ObjType customType;
static int freed;

static void CustomFree(Tcl_Obj *obj) {
    CHECK(Tcl_FetchInternalRep(obj, &customType) != NULL);
    ++freed;
}

static void CustomCopy(Tcl_Obj *original, Tcl_Obj *copy) {
    Tcl_StoreInternalRep(copy, &customType, Tcl_FetchInternalRep(original, &customType));
}

static void CustomString(Tcl_Obj *obj) {
    CHECK(Tcl_FetchInternalRep(obj, &customType)->wideValue == 35);
    CHECK(Tcl_InitStringRep(obj, "custom value", 12) != NULL);
}

static void object_types(void) {
    customType = (Tcl_ObjType){
        .name = "test type", .freeIntRepProc = CustomFree, .dupIntRepProc = CustomCopy,
        .updateStringProc = CustomString,
    };
    Tcl_RegisterObjType(&customType);
    CHECK(Tcl_GetObjType("test type") == &customType);
    Tcl_ObjInternalRep rep = {.wideValue = 35};
    Tcl_Obj *obj = Tcl_NewObj();
    Tcl_StoreInternalRep(obj, &customType, &rep);
    Tcl_InvalidateStringRep(obj);
    CHECK(!Tcl_HasStringRep(obj));
    CHECK(!strcmp(Tcl_GetString(obj), "custom value"));
    Tcl_Obj *copy = Tcl_DuplicateObj(obj);
    CHECK(Tcl_FetchInternalRep(copy, &customType)->wideValue == 35);
    Tcl_SetStringObj(copy, "ordinary", -1);
    Tcl_BounceRefCount(copy);
    Tcl_BounceRefCount(obj);
    CHECK(freed == 2);
}

static void formatting(Tcl_Interp *ip) {
    Tcl_Obj *args[] = {
        Tcl_NewStringObj("\xc3\xa9\xce\xb2", -1),
        Tcl_NewIntObj(42),
        Tcl_NewStringObj("18446744073709551616", -1),
    };
    Tcl_Obj *text = Tcl_Format(ip, "%3$Ld %2$#08x %1$4.1s", 3, args);
    CHECK(text && !strcmp(Tcl_GetString(text), "18446744073709551616 0x00002a    \xc3\xa9"));
    CHECK(Tcl_AppendFormatToObj(ip, text, " %1$s", 1, args) == TCL_OK);
    CHECK(strstr(Tcl_GetString(text), " \xc3\xa9\xce\xb2") != NULL);
    CHECK(Tcl_AppendFormatToObj(ip, text, "%d", 0, NULL) == TCL_ERROR);
    CHECK(strstr(Tcl_GetString(text), " \xc3\xa9\xce\xb2") != NULL);
    Tcl_BounceRefCount(text);
    for (size_t i = 0; i < sizeof(args) / sizeof(*args); ++i) Tcl_BounceRefCount(args[i]);
}

int main(void) {
    Tcl_Interp *ip = Tcl_CreateInterp();
    CHECK(ip);
    lists(ip);
    dicts(ip);
    strings(ip);
    numbers(ip);
    object_types();
    formatting(ip);
    Tcl_DeleteInterp(ip);
    return 0;
}
