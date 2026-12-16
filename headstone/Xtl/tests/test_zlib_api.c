#include "xtl_tcl_zlib.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check_bytes(Tcl_Obj *obj, const unsigned char *expected, Tcl_Size n) {
    Tcl_Size len;
    unsigned char *p = Tcl_GetByteArrayFromObj(obj, &len);
    assert(len == n);
    assert(!n || memcmp(p, expected, (size_t)n) == 0);
}

int main(void) {
    const unsigned char payload[] = { 'h','e','l','l','o',0,'z','l','i','b' };
    const unsigned char dictionary[] = "hello zlib dictionary hello zlib";
    Tcl_Interp *i = Tcl_CreateInterp();
    Tcl_Obj *src = Tcl_NewByteArrayObj(payload, sizeof(payload));
    Tcl_Obj *packed, *out, *dict;
    Tcl_ZlibStream def, inf;
    Tcl_Size n;
    unsigned char *p;
    int formats[] = { TCL_ZLIB_FORMAT_RAW, TCL_ZLIB_FORMAT_ZLIB, TCL_ZLIB_FORMAT_GZIP };
    size_t k;
    Tcl_IncrRefCount(src);
    assert(Tcl_ZlibCRC32(0, NULL, 0) == 0);
    assert(Tcl_ZlibAdler32(0, NULL, 0) == 1);
    assert(Tcl_ZlibCRC32(0, (const unsigned char *)"123456789", 9) == 0xcbf43926u);
    assert(Tcl_ZlibAdler32(1, (const unsigned char *)"123456789", 9) == 0x091e01deu);
    for (k = 0; k < sizeof(formats)/sizeof(formats[0]); ++k) {
        assert(Tcl_ZlibDeflate(i, formats[k], src, -1, NULL) == TCL_OK);
        packed = Tcl_GetObjResult(i);
        Tcl_IncrRefCount(packed);
        assert(Tcl_ZlibInflate(i, formats[k], packed, 0, NULL) == TCL_OK);
        check_bytes(Tcl_GetObjResult(i), payload, sizeof(payload));
        if (formats[k] != TCL_ZLIB_FORMAT_RAW) {
            assert(Tcl_ZlibInflate(i, TCL_ZLIB_FORMAT_AUTO, packed, 0, NULL) == TCL_OK);
            check_bytes(Tcl_GetObjResult(i), payload, sizeof(payload));
        }
        Tcl_DecrRefCount(packed);
    }
    dict = Tcl_NewByteArrayObj(dictionary, sizeof(dictionary) - 1);
    Tcl_IncrRefCount(dict);
    assert(Tcl_ZlibStreamInit(i, TCL_ZLIB_STREAM_DEFLATE, TCL_ZLIB_FORMAT_ZLIB, -1, NULL, &def) == TCL_OK);
    {
        Tcl_Obj *name = Tcl_ZlibStreamGetCommandName(def);
        assert(name != NULL);
        Tcl_IncrRefCount(name);
        assert(Tcl_FindCommand(i, Tcl_GetString(name), NULL, 0) != NULL);
        Tcl_DecrRefCount(name);
    }
    Tcl_ZlibStreamSetCompressionDictionary(def, dict);
    assert(Tcl_ZlibStreamPut(def, src, TCL_ZLIB_FINALIZE) == TCL_OK);
    assert(Tcl_ZlibStreamEof(def));
    packed = Tcl_NewByteArrayObj(NULL, 0); Tcl_IncrRefCount(packed);
    assert(Tcl_ZlibStreamGet(def, packed, -1) == TCL_OK);
    assert(Tcl_ZlibStreamClose(def) == TCL_OK);
    assert(Tcl_ZlibStreamInit(i, TCL_ZLIB_STREAM_INFLATE, TCL_ZLIB_FORMAT_ZLIB, 0, NULL, &inf) == TCL_OK);
    assert(Tcl_ZlibStreamPut(inf, packed, TCL_ZLIB_NO_FLUSH) == TCL_OK);
    out = Tcl_NewByteArrayObj((const unsigned char *)"!", 1); Tcl_IncrRefCount(out);
    assert(Tcl_ZlibStreamGet(inf, out, -1) == TCL_ERROR);
    Tcl_ZlibStreamSetCompressionDictionary(inf, dict);
    assert(Tcl_ZlibStreamGet(inf, out, 3) == TCL_OK);
    check_bytes(out, (const unsigned char *)"!hel", 4);
    assert(Tcl_ZlibStreamGet(inf, out, -1) == TCL_OK);
    p = Tcl_GetByteArrayFromObj(out, &n);
    assert(n == (Tcl_Size)sizeof(payload) + 1 && p[0] == '!' && !memcmp(p+1, payload, sizeof(payload)));
    assert(Tcl_ZlibStreamEof(inf));
    assert(Tcl_ZlibStreamReset(inf) == TCL_OK);
    assert(!Tcl_ZlibStreamEof(inf));
    assert(Tcl_ZlibStreamClose(inf) == TCL_OK);
    Tcl_DecrRefCount(out); Tcl_DecrRefCount(packed); Tcl_DecrRefCount(dict);
    assert(Tcl_ZlibInflate(i, TCL_ZLIB_FORMAT_ZLIB, src, 0, NULL) == TCL_ERROR);
    assert(Tcl_ZlibDeflate(i, TCL_ZLIB_FORMAT_AUTO, src, -1, NULL) == TCL_ERROR);
    Tcl_DecrRefCount(src);
    Tcl_DeleteInterp(i);
    puts("zlib API tests passed");
    return 0;
}
