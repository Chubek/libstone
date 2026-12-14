#ifndef XTL_TCL_ENCODING_H
#define XTL_TCL_ENCODING_H

/* Include from tcl.h after Tcl_Size, Tcl_Obj and Tcl_DString are declared. */
typedef struct Tcl_Encoding_ *Tcl_Encoding;
typedef struct Tcl_EncodingState_ *Tcl_EncodingState;
typedef int (Tcl_EncodingConvertProc)(void *, const char *, int, int,
        Tcl_EncodingState *, char *, int, int *, int *, int *);
typedef void (Tcl_EncodingFreeProc)(void *);
typedef struct Tcl_EncodingType {
    const char *encodingName;
    Tcl_EncodingConvertProc *toUtfProc, *fromUtfProc;
    Tcl_EncodingFreeProc *freeProc;
    void *clientData;
    Tcl_Size nullSize;
} Tcl_EncodingType;

#define TCL_ENCODING_START 0x01
#define TCL_ENCODING_END 0x02
#define TCL_ENCODING_STOPONERROR 0
#define TCL_ENCODING_NO_TERMINATE 0x08
#define TCL_ENCODING_CHAR_LIMIT 0x10
#define TCL_ENCODING_PROFILE_STRICT 0
#define TCL_ENCODING_PROFILE_TCL8 0x01000000
#define TCL_ENCODING_PROFILE_REPLACE 0x02000000
#define TCL_CONVERT_MULTIBYTE (-1)
#define TCL_CONVERT_SYNTAX (-2)
#define TCL_CONVERT_UNKNOWN (-3)
#define TCL_CONVERT_NOSPACE (-4)

Tcl_Encoding Tcl_GetEncoding(Tcl_Interp *, const char *);
Tcl_Encoding Tcl_CreateEncoding(const Tcl_EncodingType *);
void Tcl_FreeEncoding(Tcl_Encoding);
int Tcl_GetEncodingFromObj(Tcl_Interp *, Tcl_Obj *, Tcl_Encoding *);
/* The name for a non-NULL token is borrowed until that token is deleted.
 * The NULL-token system-name borrow remains valid until process termination,
 * including across concurrent system-encoding replacement. */
const char *Tcl_GetEncodingName(Tcl_Encoding);
/* Lists built-in, registered and discoverable file encodings. */
void Tcl_GetEncodingNames(Tcl_Interp *);
/* The returned Tcl_Obj is borrowed until this thread fetches a changed path.
 * The underlying search path is shared by all threads. */
Tcl_Obj *Tcl_GetEncodingSearchPath(void);
int Tcl_SetEncodingSearchPath(Tcl_Obj *);
Tcl_Size Tcl_GetEncodingNulLength(Tcl_Encoding);
int Tcl_SetSystemEncoding(Tcl_Interp *, const char *);
int Tcl_ExternalToUtfEx(Tcl_Interp *, Tcl_Encoding, const char *, Tcl_Size,
        int, Tcl_EncodingState *, char *, Tcl_Size, Tcl_Size *, Tcl_Size *, Tcl_Size *);
int Tcl_UtfToExternalEx(Tcl_Interp *, Tcl_Encoding, const char *, Tcl_Size,
        int, Tcl_EncodingState *, char *, Tcl_Size, Tcl_Size *, Tcl_Size *, Tcl_Size *);
int Tcl_ExternalToUtf(Tcl_Interp *, Tcl_Encoding, const char *, Tcl_Size,
        int, Tcl_EncodingState *, char *, Tcl_Size, int *, int *, int *);
int Tcl_UtfToExternal(Tcl_Interp *, Tcl_Encoding, const char *, Tcl_Size,
        int, Tcl_EncodingState *, char *, Tcl_Size, int *, int *, int *);
int Tcl_ExternalToUtfDStringEx(Tcl_Interp *, Tcl_Encoding, const char *, Tcl_Size,
        int, Tcl_DString *, Tcl_Size *);
int Tcl_UtfToExternalDStringEx(Tcl_Interp *, Tcl_Encoding, const char *, Tcl_Size,
        int, Tcl_DString *, Tcl_Size *);
char *Tcl_ExternalToUtfDString(Tcl_Encoding, const char *, Tcl_Size, Tcl_DString *);
char *Tcl_UtfToExternalDString(Tcl_Encoding, const char *, Tcl_Size, Tcl_DString *);
char *Tcl_TranslateFileName(Tcl_Interp *, const char *, Tcl_DString *);
#endif
