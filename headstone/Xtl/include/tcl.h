/* tcl.h -- Xtl's Tcl-compliant C API surface.
 *
 * This header exposes Xtl's Tcl 9 source-level C API subset. Compile
 * with Xtl's include directory before any system Tcl headers and link
 * against Xtl. The types and functions are implemented by Xtl.
 */
#ifndef XTL_TCL_H
#define XTL_TCL_H

#include "xtl.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- version (compat target, not upstream headers) ---- */
#define TCL_MAJOR_VERSION 9
#define TCL_MINOR_VERSION 1
#define TCL_ALPHA_RELEASE 0
#define TCL_BETA_RELEASE 1
#define TCL_FINAL_RELEASE 2
#define TCL_RELEASE_LEVEL TCL_FINAL_RELEASE
#define TCL_RELEASE_SERIAL 1
#define TCL_VERSION "9.1"
#define TCL_PATCH_LEVEL "9.1.1"
#define XTL_PROVIDES_TCL_H 1

/* ---- types (same objects as Xtl; see docs/values-and-ownership.md) ---- */
typedef Xtl_Interp Tcl_Interp;
typedef Xtl_Obj Tcl_Obj;
typedef void *ClientData;
typedef ptrdiff_t Tcl_Size;
#define TCL_SIZE_MAX PTRDIFF_MAX
#define TCL_INDEX_NONE ((Tcl_Size)-1)
#define TCL_AUTO_LENGTH ((Tcl_Size)-1)
#define TCL_IO_FAILURE ((Tcl_Size)-1)
#define TCL_SIZE_MODIFIER "t"
typedef int (Tcl_CmdProc)(ClientData clientData, Tcl_Interp *interp,
                          int argc, const char *argv[]);
typedef int (Tcl_ObjCmdProc)(ClientData clientData, Tcl_Interp *interp,
                             int objc, Tcl_Obj *const *objv);
typedef int (Tcl_ObjCmdProc2)(ClientData clientData, Tcl_Interp *interp,
                              Tcl_Size objc, Tcl_Obj *const *objv);
typedef void (Tcl_CmdDeleteProc)(ClientData clientData);
typedef void (Tcl_NamespaceDeleteProc)(ClientData clientData);
typedef void (Tcl_FreeProc)(void *blockPtr);
typedef struct CommandEntry *Tcl_Command;
typedef struct Tcl_InterpState_ *Tcl_InterpState;
typedef struct Tcl_DString Tcl_DString;
typedef struct Tcl_Namespace {
    char *name;
    char *fullName;
    ClientData clientData;
    Tcl_NamespaceDeleteProc *deleteProc;
    struct Tcl_Namespace *parentPtr;
} Tcl_Namespace;

/* ---- interp lifecycle ---- */
Tcl_Interp *Tcl_CreateInterp(void);
void Tcl_DeleteInterp(Tcl_Interp *interp);
int Tcl_Init(Tcl_Interp *interp);
int Tcl_InterpDeleted(Tcl_Interp *interp);
int Tcl_InterpActive(Tcl_Interp *interp);
void Tcl_Preserve(ClientData clientData);
void Tcl_Release(ClientData clientData);
void Tcl_EventuallyFree(ClientData clientData, Tcl_FreeProc *freeProc);

/* ---- eval ---- */
int Tcl_Eval(Tcl_Interp *interp, const char *script);
int Tcl_EvalEx(Tcl_Interp *interp, const char *script, Tcl_Size numBytes, int flags);
int Tcl_EvalObjEx(Tcl_Interp *interp, Tcl_Obj *objPtr, int flags);
int Tcl_EvalObjv(Tcl_Interp *interp, Tcl_Size objc, Tcl_Obj *const *objv, int flags);
int Tcl_EvalFile(Tcl_Interp *interp, const char *fileName);
int Tcl_VarEval(Tcl_Interp *interp, ...);
int Tcl_GlobalEval(Tcl_Interp *interp, const char *script);
int Tcl_GlobalEvalObj(Tcl_Interp *interp, Tcl_Obj *objPtr);
int Tcl_CommandComplete(const char *script);
Tcl_Obj *Tcl_SubstObj(Tcl_Interp *interp, Tcl_Obj *obj, int flags);
#define TCL_SUBST_COMMANDS 1
#define TCL_SUBST_VARIABLES 2
#define TCL_SUBST_BACKSLASHES 4
#define TCL_SUBST_ALL 7
void Tcl_AllowExceptions(Tcl_Interp *interp);
Tcl_Size Tcl_SetRecursionLimit(Tcl_Interp *interp, Tcl_Size depth);
#define TCL_NO_EVAL       0x010000
#define TCL_EVAL_GLOBAL   0x020000
#define TCL_EVAL_DIRECT   0x040000
#define TCL_EVAL_INVOKE   0x080000
#define TCL_CANCEL_UNWIND 0x100000
#define TCL_EVAL_NOERR    0x200000

/* ---- result ---- */
Tcl_Obj *Tcl_GetObjResult(Tcl_Interp *interp);
void Tcl_SetObjResult(Tcl_Interp *interp, Tcl_Obj *objPtr);
void Tcl_ResetResult(Tcl_Interp *interp);
const char *Tcl_GetStringResult(Tcl_Interp *interp);
int Tcl_GetErrorLine(Tcl_Interp *interp);
void Tcl_SetErrorLine(Tcl_Interp *interp, int lineNum);
void Tcl_TransferResult(Tcl_Interp *sourceInterp, int code, Tcl_Interp *targetInterp);
Tcl_InterpState Tcl_SaveInterpState(Tcl_Interp *interp, int status);
int Tcl_RestoreInterpState(Tcl_Interp *interp, Tcl_InterpState state);
void Tcl_DiscardInterpState(Tcl_InterpState state);

/* ---- objects ---- */
typedef long long Tcl_WideInt;
typedef unsigned long long Tcl_WideUInt;
typedef int Tcl_UniChar;
#define TCL_UTF_MAX 4
typedef struct Tcl_DictSearch {
    void *state;
    Tcl_Size index;
} Tcl_DictSearch;

typedef void (Tcl_FreeInternalRepProc)(Tcl_Obj *);
typedef void (Tcl_DupInternalRepProc)(Tcl_Obj *, Tcl_Obj *);
typedef void (Tcl_UpdateStringProc)(Tcl_Obj *);
typedef int (Tcl_SetFromAnyProc)(Tcl_Interp *, Tcl_Obj *);
typedef Tcl_Size (Tcl_ObjTypeLengthProc)(Tcl_Obj *);
typedef int (Tcl_ObjTypeIndexProc)(Tcl_Interp *, Tcl_Obj *, Tcl_Size, Tcl_Obj **);
typedef int (Tcl_ObjTypeSliceProc)(Tcl_Interp *, Tcl_Obj *, Tcl_Size, Tcl_Size, Tcl_Obj **);
typedef int (Tcl_ObjTypeReverseProc)(Tcl_Interp *, Tcl_Obj *, Tcl_Obj **);
typedef int (Tcl_ObjTypeGetElements)(Tcl_Interp *, Tcl_Obj *, Tcl_Size *, Tcl_Obj ***);
typedef Tcl_Obj *(Tcl_ObjTypeSetElement)(Tcl_Interp *, Tcl_Obj *, Tcl_Size, Tcl_Obj *const *, Tcl_Obj *);
typedef int (Tcl_ObjTypeReplaceProc)(Tcl_Interp *, Tcl_Obj *, Tcl_Size, Tcl_Size, Tcl_Size, Tcl_Obj *const *);
typedef int (Tcl_ObjTypeInOperatorProc)(Tcl_Interp *, Tcl_Obj *, Tcl_Obj *, int *);

typedef struct Tcl_ObjType {
    const char *name;
    Tcl_FreeInternalRepProc *freeIntRepProc;
    Tcl_DupInternalRepProc *dupIntRepProc;
    Tcl_UpdateStringProc *updateStringProc;
    Tcl_SetFromAnyProc *setFromAnyProc;
    size_t version;
    Tcl_ObjTypeLengthProc *lengthProc;
    Tcl_ObjTypeIndexProc *indexProc;
    Tcl_ObjTypeSliceProc *sliceProc;
    Tcl_ObjTypeReverseProc *reverseProc;
    Tcl_ObjTypeGetElements *getElementsProc;
    Tcl_ObjTypeSetElement *setElementProc;
    Tcl_ObjTypeReplaceProc *replaceProc;
    Tcl_ObjTypeInOperatorProc *inOperProc;
} Tcl_ObjType;

#define TCL_OBJTYPE_V0 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL
#define TCL_OBJTYPE_V1(a) offsetof(Tcl_ObjType, indexProc), a, NULL, NULL, NULL, NULL, NULL, NULL, NULL
#define TCL_OBJTYPE_V2(a,b,c,d,e,f,g,h) sizeof(Tcl_ObjType), a,b,c,d,e,f,g,h

typedef union Tcl_ObjInternalRep {
    long longValue;
    double doubleValue;
    void *otherValuePtr;
    Tcl_WideInt wideValue;
    struct { void *ptr1, *ptr2; } twoPtrValue;
    struct { void *ptr; unsigned long value; } ptrAndLongRep;
    struct { void *ptr; Tcl_Size size; } ptrAndSize;
} Tcl_ObjInternalRep;

void Tcl_RegisterObjType(const Tcl_ObjType *type);
const Tcl_ObjType *Tcl_GetObjType(const char *name);
int Tcl_AppendAllObjTypes(Tcl_Interp *interp, Tcl_Obj *obj);
int Tcl_ConvertToType(Tcl_Interp *interp, Tcl_Obj *obj, const Tcl_ObjType *type);
void Tcl_FreeInternalRep(Tcl_Obj *obj);
char *Tcl_InitStringRep(Tcl_Obj *obj, const char *bytes, size_t length);
int Tcl_HasStringRep(Tcl_Obj *obj);
void Tcl_StoreInternalRep(Tcl_Obj *obj, const Tcl_ObjType *type, const Tcl_ObjInternalRep *rep);
Tcl_ObjInternalRep *Tcl_FetchInternalRep(Tcl_Obj *obj, const Tcl_ObjType *type);

#define TCL_NUMBER_INT 2
#define TCL_NUMBER_BIG 3
#define TCL_NUMBER_DOUBLE 4
#define TCL_NUMBER_NAN 5
#define TCL_DONT_USE_BRACES 1
#define TCL_DONT_QUOTE_HASH 8
#define TCL_EXACT 1
#define TCL_NULL_OK 32
#define TCL_INDEX_TEMP_TABLE 64
#define TCL_MATCH_NOCASE 1

Tcl_Obj *Tcl_NewObj(void);
Tcl_Obj *Tcl_NewStringObj(const char *bytes, Tcl_Size length);
Tcl_Obj *Tcl_NewUnicodeObj(const Tcl_UniChar *unicode, Tcl_Size length);
Tcl_Obj *Tcl_NewByteArrayObj(const unsigned char *bytes, Tcl_Size length);
Tcl_Obj *Tcl_NewIntObj(int value);
Tcl_Obj *Tcl_NewLongObj(long value);
Tcl_Obj *Tcl_NewWideIntObj(Tcl_WideInt value);
Tcl_Obj *Tcl_NewWideUIntObj(Tcl_WideUInt value);
Tcl_Obj *Tcl_NewDoubleObj(double value);
Tcl_Obj *Tcl_NewBooleanObj(int value);
Tcl_Obj *Tcl_NewListObj(Tcl_Size objc, Tcl_Obj *const *objv);
Tcl_Obj *Tcl_NewDictObj(void);
Tcl_Obj *Tcl_DuplicateObj(Tcl_Obj *objPtr);
void Tcl_IncrRefCount(Tcl_Obj *objPtr);
void Tcl_DecrRefCount(Tcl_Obj *objPtr);
void Tcl_BounceRefCount(Tcl_Obj *objPtr);
int Tcl_IsShared(Tcl_Obj *objPtr);
void Tcl_InvalidateStringRep(Tcl_Obj *objPtr);
char *Tcl_GetString(Tcl_Obj *objPtr);
char *Tcl_GetStringFromObj(Tcl_Obj *objPtr, Tcl_Size *lenPtr);
Tcl_UniChar *Tcl_GetUnicode(Tcl_Obj *objPtr);
Tcl_UniChar *Tcl_GetUnicodeFromObj(Tcl_Obj *objPtr, Tcl_Size *length);
int Tcl_GetUniChar(Tcl_Obj *objPtr, Tcl_Size index);
Tcl_Size Tcl_GetCharLength(Tcl_Obj *objPtr);
Tcl_Obj *Tcl_GetRange(Tcl_Obj *objPtr, Tcl_Size first, Tcl_Size last);
int Tcl_IsEmpty(Tcl_Obj *objPtr);
void Tcl_SetStringObj(Tcl_Obj *objPtr, const char *bytes, Tcl_Size length);
void Tcl_SetUnicodeObj(Tcl_Obj *objPtr, const Tcl_UniChar *unicode, Tcl_Size length);
void Tcl_SetByteArrayObj(Tcl_Obj *objPtr, const unsigned char *bytes, Tcl_Size length);
unsigned char *Tcl_GetByteArrayFromObj(Tcl_Obj *objPtr, Tcl_Size *length);
unsigned char *Tcl_GetBytesFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr, Tcl_Size *length);
unsigned char *Tcl_SetByteArrayLength(Tcl_Obj *objPtr, Tcl_Size length);
void Tcl_AppendToObj(Tcl_Obj *objPtr, const char *bytes, Tcl_Size length);
void Tcl_AppendUnicodeToObj(Tcl_Obj *objPtr, const Tcl_UniChar *unicode, Tcl_Size length);
void Tcl_AppendObjToObj(Tcl_Obj *objPtr, Tcl_Obj *appendObj);
void Tcl_AppendStringsToObj(Tcl_Obj *objPtr, ...);
void Tcl_AppendLimitedToObj(Tcl_Obj *objPtr, const char *bytes, Tcl_Size length,
                            Tcl_Size limit, const char *ellipsis);
Tcl_Obj *Tcl_ObjPrintf(const char *format, ...);
void Tcl_AppendPrintfToObj(Tcl_Obj *objPtr, const char *format, ...);
Tcl_Obj *Tcl_Format(Tcl_Interp *interp, const char *format, Tcl_Size objc, Tcl_Obj *const *objv);
int Tcl_AppendFormatToObj(Tcl_Interp *interp, Tcl_Obj *obj, const char *format,
                          Tcl_Size objc, Tcl_Obj *const *objv);
void Tcl_SetObjLength(Tcl_Obj *objPtr, Tcl_Size length);
int Tcl_AttemptSetObjLength(Tcl_Obj *objPtr, Tcl_Size length);
Tcl_Obj *Tcl_ConcatObj(Tcl_Size objc, Tcl_Obj *const *objv);
void Tcl_SetIntObj(Tcl_Obj *objPtr, int value);
void Tcl_SetLongObj(Tcl_Obj *objPtr, long value);
void Tcl_SetWideIntObj(Tcl_Obj *objPtr, Tcl_WideInt value);
void Tcl_SetWideUIntObj(Tcl_Obj *objPtr, Tcl_WideUInt value);
void Tcl_SetDoubleObj(Tcl_Obj *objPtr, double value);
void Tcl_SetBooleanObj(Tcl_Obj *objPtr, int value);
int Tcl_GetIntFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr, int *out);
int Tcl_GetLongFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr, long *out);
int Tcl_GetSizeIntFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr, Tcl_Size *out);
int Tcl_GetWideIntFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr, Tcl_WideInt *out);
int Tcl_GetWideUIntFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr, Tcl_WideUInt *out);
int Tcl_GetIntForIndex(Tcl_Interp *interp, Tcl_Obj *objPtr, Tcl_Size endValue, Tcl_Size *out);
int Tcl_GetDoubleFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr, double *out);
int Tcl_GetBooleanFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr, int *out);
int Tcl_GetBoolFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr, int flags, char *out);
int Tcl_GetInt(Tcl_Interp *interp, const char *src, int *out);
int Tcl_GetDouble(Tcl_Interp *interp, const char *src, double *out);
int Tcl_GetBoolean(Tcl_Interp *interp, const char *src, int *out);
int Tcl_GetBool(Tcl_Interp *interp, const char *src, int flags, char *out);
int Tcl_GetNumberFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr, void **number, int *type);
int Tcl_GetNumber(Tcl_Interp *interp, const char *bytes, Tcl_Size length, void **number, int *type);
void Tcl_PrintDouble(Tcl_Interp *interp, double value, char *dst);
#define TCL_DOUBLE_SPACE 26

void Tcl_SetListObj(Tcl_Obj *objPtr, Tcl_Size objc, Tcl_Obj *const *objv);
int Tcl_ListObjAppendElement(Tcl_Interp *interp, Tcl_Obj *listPtr,
                             Tcl_Obj *objPtr);
int Tcl_ListObjAppendList(Tcl_Interp *interp, Tcl_Obj *listPtr, Tcl_Obj *elements);
int Tcl_ListObjGetElements(Tcl_Interp *interp, Tcl_Obj *listPtr, Tcl_Size *objcPtr,
                           Tcl_Obj ***objvPtr);
int Tcl_ListObjLength(Tcl_Interp *interp, Tcl_Obj *listPtr, Tcl_Size *lenPtr);
int Tcl_ListObjIndex(Tcl_Interp *interp, Tcl_Obj *listPtr, Tcl_Size index,
                     Tcl_Obj **objPtrPtr);
int Tcl_ListObjReplace(Tcl_Interp *interp, Tcl_Obj *listPtr, Tcl_Size first,
                       Tcl_Size count, Tcl_Size objc, Tcl_Obj *const *objv);
int Tcl_ListObjRange(Tcl_Interp *interp, Tcl_Obj *listPtr, Tcl_Size first,
                     Tcl_Size last, Tcl_Obj **result);
int Tcl_ListObjRepeat(Tcl_Interp *interp, Tcl_Size count, Tcl_Size objc,
                      Tcl_Obj *const *objv, Tcl_Obj **result);
int Tcl_ListObjReverse(Tcl_Interp *interp, Tcl_Obj *listPtr, Tcl_Obj **result);

int Tcl_DictObjGet(Tcl_Interp *interp, Tcl_Obj *dict, Tcl_Obj *key, Tcl_Obj **value);
int Tcl_DictObjPut(Tcl_Interp *interp, Tcl_Obj *dict, Tcl_Obj *key, Tcl_Obj *value);
int Tcl_DictObjRemove(Tcl_Interp *interp, Tcl_Obj *dict, Tcl_Obj *key);
int Tcl_DictObjSize(Tcl_Interp *interp, Tcl_Obj *dict, Tcl_Size *size);
int Tcl_DictObjFirst(Tcl_Interp *interp, Tcl_Obj *dict, Tcl_DictSearch *search,
                     Tcl_Obj **key, Tcl_Obj **value, int *done);
void Tcl_DictObjNext(Tcl_DictSearch *search, Tcl_Obj **key, Tcl_Obj **value, int *done);
void Tcl_DictObjDone(Tcl_DictSearch *search);
int Tcl_DictObjPutKeyList(Tcl_Interp *interp, Tcl_Obj *dict, Tcl_Size keyc,
                          Tcl_Obj *const *keyv, Tcl_Obj *value);
int Tcl_DictObjRemoveKeyList(Tcl_Interp *interp, Tcl_Obj *dict, Tcl_Size keyc,
                             Tcl_Obj *const *keyv);

int Tcl_SplitList(Tcl_Interp *interp, const char *list, Tcl_Size *argc, const char ***argv);
char *Tcl_Merge(Tcl_Size argc, const char *const *argv);
const char *Tcl_Concat(Tcl_Size argc, const char *const *argv);
Tcl_Size Tcl_ScanElement(const char *src, int *flags);
Tcl_Size Tcl_ScanCountedElement(const char *src, Tcl_Size length, int *flags);
Tcl_Size Tcl_ConvertElement(const char *src, char *dst, int flags);
Tcl_Size Tcl_ConvertCountedElement(const char *src, Tcl_Size length, char *dst, int flags);
int Tcl_GetIndexFromObj(Tcl_Interp *interp, Tcl_Obj *obj, const char *const *table,
                        const char *msg, int flags, int *index);
int Tcl_GetIndexFromObjStruct(Tcl_Interp *interp, Tcl_Obj *obj, const void *table,
                              Tcl_Size stride, const char *msg, int flags, void *index);
int Tcl_StringMatch(const char *string, const char *pattern);
int Tcl_StringCaseMatch(const char *string, const char *pattern, int flags);
Tcl_Size Tcl_UniCharToUtf(int code, char *bytes);
Tcl_Size Tcl_UtfToUniChar(const char *bytes, int *code);
Tcl_Size Tcl_NumUtfChars(const char *bytes, Tcl_Size length);
Tcl_Size Tcl_UniCharLen(const Tcl_UniChar *unicode);
struct Tcl_DString;
char *Tcl_UniCharToUtfDString(const Tcl_UniChar *unicode, Tcl_Size length, struct Tcl_DString *string);
Tcl_UniChar *Tcl_UtfToUniCharDString(const char *bytes, Tcl_Size length, struct Tcl_DString *string);
int Tcl_UtfNcmp(const char *left, const char *right, size_t count);
int Tcl_UtfNcasecmp(const char *left, const char *right, size_t count);
int Tcl_UtfCharComplete(const char *bytes, Tcl_Size length);
const char *Tcl_UtfFindFirst(const char *bytes, int code);
const char *Tcl_UtfFindLast(const char *bytes, int code);
const char *Tcl_UtfNext(const char *bytes);
const char *Tcl_UtfPrev(const char *bytes, const char *start);
int Tcl_UniCharAtIndex(const char *bytes, Tcl_Size index);
const char *Tcl_UtfAtIndex(const char *bytes, Tcl_Size index);
Tcl_Size Tcl_UtfBackslash(const char *bytes, int *read, char *out);

/* ---- variables ---- */
Tcl_Obj *Tcl_SetVar2Ex(Tcl_Interp *interp, const char *part1, const char *part2,
                       Tcl_Obj *newValuePtr, int flags);
Tcl_Obj *Tcl_GetVar2Ex(Tcl_Interp *interp, const char *part1, const char *part2,
                       int flags);
int Tcl_UnsetVar(Tcl_Interp *interp, const char *varName, int flags);
int Tcl_UnsetVar2(Tcl_Interp *interp, const char *part1, const char *part2, int flags);
const char *Tcl_SetVar2(Tcl_Interp *interp, const char *part1, const char *part2,
                        const char *value, int flags);
const char *Tcl_GetVar2(Tcl_Interp *interp, const char *part1, const char *part2, int flags);
Tcl_Obj *Tcl_ObjSetVar2(Tcl_Interp *interp, Tcl_Obj *part1, Tcl_Obj *part2,
                        Tcl_Obj *value, int flags);
Tcl_Obj *Tcl_ObjGetVar2(Tcl_Interp *interp, Tcl_Obj *part1, Tcl_Obj *part2, int flags);
int Tcl_UpVar(Tcl_Interp *interp, const char *frameName, const char *sourceName,
              const char *localName, int flags);
int Tcl_UpVar2(Tcl_Interp *interp, const char *frameName, const char *part1,
               const char *part2, const char *localName, int flags);
#define Tcl_SetVar(interp, n, v, f) Tcl_SetVar2(interp, n, NULL, v, f)
#define Tcl_GetVar(interp, n, f) Tcl_GetVar2(interp, n, NULL, f)
#define TCL_GLOBAL_ONLY 1
#define TCL_NAMESPACE_ONLY 2
#define TCL_APPEND_VALUE 4
#define TCL_LIST_ELEMENT 8
#define TCL_LEAVE_ERR_MSG 0x200

/* ---- commands ---- */
Tcl_Command Tcl_CreateObjCommand(Tcl_Interp *interp, const char *cmdName,
                                 Tcl_ObjCmdProc *proc, ClientData clientData,
                                 Tcl_CmdDeleteProc *deleteProc);
Tcl_Command Tcl_CreateObjCommand2(Tcl_Interp *interp, const char *cmdName,
                                  Tcl_ObjCmdProc2 *proc, ClientData clientData,
                                  Tcl_CmdDeleteProc *deleteProc);
Tcl_Command Tcl_CreateCommand(Tcl_Interp *interp, const char *cmdName,
                              Tcl_CmdProc *proc, ClientData clientData,
                              Tcl_CmdDeleteProc *deleteProc);
int Tcl_DeleteCommand(Tcl_Interp *interp, const char *cmdName);
int Tcl_DeleteCommandFromToken(Tcl_Interp *interp, Tcl_Command token);
typedef struct Tcl_CmdInfo {
    int isNativeObjectProc;
    Tcl_ObjCmdProc *objProc;
    ClientData objClientData;
    Tcl_CmdProc *proc;
    ClientData clientData;
    Tcl_CmdDeleteProc *deleteProc;
    ClientData deleteData;
    Tcl_Namespace *namespacePtr;
    Tcl_ObjCmdProc2 *objProc2;
    ClientData objClientData2;
} Tcl_CmdInfo;
int Tcl_GetCommandInfo(Tcl_Interp *interp, const char *cmdName,
                       Tcl_CmdInfo *infoPtr);
int Tcl_SetCommandInfo(Tcl_Interp *interp, const char *cmdName, const Tcl_CmdInfo *infoPtr);
int Tcl_GetCommandInfoFromToken(Tcl_Command token, Tcl_CmdInfo *infoPtr);
int Tcl_SetCommandInfoFromToken(Tcl_Command token, const Tcl_CmdInfo *infoPtr);
const char *Tcl_GetCommandName(Tcl_Interp *interp, Tcl_Command token);
void Tcl_GetCommandFullName(Tcl_Interp *interp, Tcl_Command token, Tcl_Obj *objPtr);
Tcl_Command Tcl_GetCommandFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr);
Tcl_Command Tcl_FindCommand(Tcl_Interp *interp, const char *name,
                             Tcl_Namespace *contextNsPtr, int flags);

/* ---- expressions ---- */
int Tcl_ExprLong(Tcl_Interp *interp, const char *expr, long *out);
int Tcl_ExprDouble(Tcl_Interp *interp, const char *expr, double *out);
int Tcl_ExprBoolean(Tcl_Interp *interp, const char *expr, int *out);
int Tcl_ExprObj(Tcl_Interp *interp, Tcl_Obj *expr, Tcl_Obj **result);
int Tcl_ExprLongObj(Tcl_Interp *interp, Tcl_Obj *expr, long *out);
int Tcl_ExprDoubleObj(Tcl_Interp *interp, Tcl_Obj *expr, double *out);
int Tcl_ExprBooleanObj(Tcl_Interp *interp, Tcl_Obj *expr, int *out);
int Tcl_ExprString(Tcl_Interp *interp, const char *expr);

/* ---- errors ---- */
void Tcl_SetError(Tcl_Interp *interp, const char *fmt, ...);
int Tcl_WrongArgs(Tcl_Interp *interp, const char *message);
#define TCL_STATIC ((Tcl_FreeProc *)0)
#define TCL_VOLATILE ((Tcl_FreeProc *)1)
#define TCL_DYNAMIC ((Tcl_FreeProc *)3)
void Tcl_SetResult(Tcl_Interp *interp, const char *result, Tcl_FreeProc *freeProc);
void Tcl_AppendResult(Tcl_Interp *interp, ...);
void Tcl_AppendElement(Tcl_Interp *interp, const char *element);
void Tcl_WrongNumArgs(Tcl_Interp *interp, Tcl_Size objc, Tcl_Obj *const *objv,
                      const char *message);
void Tcl_AddErrorInfo(Tcl_Interp *interp, const char *message);
void Tcl_AddObjErrorInfo(Tcl_Interp *interp, const char *message, Tcl_Size length);
void Tcl_AppendObjToErrorInfo(Tcl_Interp *interp, Tcl_Obj *objPtr);
void Tcl_SetObjErrorCode(Tcl_Interp *interp, Tcl_Obj *errorObjPtr);
void Tcl_SetErrorCode(Tcl_Interp *interp, ...);
const char *Tcl_PosixError(Tcl_Interp *interp);
int Tcl_GetErrno(void);
void Tcl_SetErrno(int value);
const char *Tcl_ErrnoId(void);
const char *Tcl_ErrnoMsg(int value);
void Tcl_LogCommandInfo(Tcl_Interp *interp, const char *script, const char *command,
                        Tcl_Size length);
Tcl_Obj *Tcl_GetReturnOptions(Tcl_Interp *interp, int code);
int Tcl_SetReturnOptions(Tcl_Interp *interp, Tcl_Obj *options);

/* ---- version ---- */
void Tcl_GetVersion(int *major, int *minor, int *patchLevel, int *type);

#include "xtl_tcl_util.h"
#include "xtl_tcl_async.h"
#include "xtl_tcl_zlib.h"
#include "xtl_tcl_parse.h"
#ifndef _WIN32
#include "xtl_tcl_unicode.h"
#include "xtl_tcl_encoding.h"
#include "xtl_tcl_thread.h"
#include "xtl_tcl_environment.h"
#include "xtl_tcl_channels.h"
#endif

#ifdef __cplusplus
}
#endif

#endif /* XTL_TCL_H */
