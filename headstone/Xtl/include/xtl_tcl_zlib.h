#ifndef XTL_TCL_ZLIB_H
#define XTL_TCL_ZLIB_H

#include <tcl.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Tcl_ZLibStream_ *Tcl_ZlibStream;
#define TCL_ZLIB_FORMAT_RAW 1
#define TCL_ZLIB_FORMAT_ZLIB 2
#define TCL_ZLIB_FORMAT_GZIP 4
#define TCL_ZLIB_FORMAT_AUTO 8
#define TCL_ZLIB_STREAM_DEFLATE 16
#define TCL_ZLIB_STREAM_INFLATE 32
#define TCL_ZLIB_COMPRESS_NONE 0
#define TCL_ZLIB_COMPRESS_FAST 1
#define TCL_ZLIB_COMPRESS_BEST 9
#define TCL_ZLIB_COMPRESS_DEFAULT (-1)
#define TCL_ZLIB_NO_FLUSH 0
#define TCL_ZLIB_FLUSH 2
#define TCL_ZLIB_FULLFLUSH 3
#define TCL_ZLIB_FINALIZE 4

int Tcl_ZlibDeflate(Tcl_Interp *, int, Tcl_Obj *, int, Tcl_Obj *);
int Tcl_ZlibInflate(Tcl_Interp *, int, Tcl_Obj *, Tcl_Size, Tcl_Obj *);
unsigned Tcl_ZlibCRC32(unsigned, const unsigned char *, Tcl_Size);
unsigned Tcl_ZlibAdler32(unsigned, const unsigned char *, Tcl_Size);
int Tcl_ZlibStreamInit(Tcl_Interp *, int, int, int, Tcl_Obj *, Tcl_ZlibStream *);
Tcl_Obj *Tcl_ZlibStreamGetCommandName(Tcl_ZlibStream);
int Tcl_ZlibStreamEof(Tcl_ZlibStream);
int Tcl_ZlibStreamChecksum(Tcl_ZlibStream);
int Tcl_ZlibStreamPut(Tcl_ZlibStream, Tcl_Obj *, int);
int Tcl_ZlibStreamGet(Tcl_ZlibStream, Tcl_Obj *, Tcl_Size);
int Tcl_ZlibStreamClose(Tcl_ZlibStream);
int Tcl_ZlibStreamReset(Tcl_ZlibStream);
void Tcl_ZlibStreamSetCompressionDictionary(Tcl_ZlibStream, Tcl_Obj *);

#ifdef __cplusplus
}
#endif
#endif
