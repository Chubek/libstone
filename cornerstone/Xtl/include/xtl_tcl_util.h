#ifndef XTL_TCL_UTIL_H
#define XTL_TCL_UTIL_H

/* Included by tcl.h after the common Tcl types. */
typedef void (Tcl_PanicProc)(const char *format, ...);
#ifdef __cplusplus
[[noreturn]]
#else
_Noreturn
#endif
void Tcl_Panic(const char *format, ...);
const char *Tcl_SetPanicProc(Tcl_PanicProc *proc);
#define Tcl_ConsolePanic ((Tcl_PanicProc *)0)

void *Tcl_Alloc(size_t size);
void Tcl_Free(void *ptr);
void *Tcl_Realloc(void *ptr, size_t size);
void *Tcl_AttemptAlloc(size_t size);
void *Tcl_AttemptRealloc(void *ptr, size_t size);

#define ckalloc Tcl_Alloc
#define ckfree Tcl_Free
#define ckrealloc Tcl_Realloc
#define attemptckalloc Tcl_AttemptAlloc
#define attemptckrealloc Tcl_AttemptRealloc

#define TCL_DSTRING_STATIC_SIZE 200
typedef struct Tcl_DString {
    char *string;
    Tcl_Size length;
    Tcl_Size spaceAvl;
    char staticSpace[TCL_DSTRING_STATIC_SIZE];
} Tcl_DString;

#define Tcl_DStringLength(dsPtr) ((dsPtr)->length)
#define Tcl_DStringValue(dsPtr) ((dsPtr)->string)

void Tcl_DStringInit(Tcl_DString *dsPtr);
char *Tcl_DStringAppend(Tcl_DString *dsPtr, const char *bytes, Tcl_Size length);
char *Tcl_DStringAppendElement(Tcl_DString *dsPtr, const char *element);
void Tcl_DStringStartSublist(Tcl_DString *dsPtr);
void Tcl_DStringEndSublist(Tcl_DString *dsPtr);
void Tcl_DStringSetLength(Tcl_DString *dsPtr, Tcl_Size length);
void Tcl_DStringFree(Tcl_DString *dsPtr);
void Tcl_DStringResult(Tcl_Interp *interp, Tcl_DString *dsPtr);
void Tcl_DStringGetResult(Tcl_Interp *interp, Tcl_DString *dsPtr);
Tcl_Obj *Tcl_DStringToObj(Tcl_DString *dsPtr);

#define TCL_SMALL_HASH_TABLE 4
#define TCL_STRING_KEYS 0
#define TCL_ONE_WORD_KEYS 1
#define TCL_CUSTOM_PTR_KEYS (-1)
#define TCL_CUSTOM_TYPE_KEYS (-2)
#define TCL_HASH_KEY_TYPE_VERSION 1
#define TCL_HASH_KEY_RANDOMIZE_HASH 0x1
#define TCL_HASH_KEY_SYSTEM_HASH 0x2
#define TCL_HASH_KEY_DIRECT_COMPARE 0x4

typedef struct Tcl_HashEntry Tcl_HashEntry;
typedef struct Tcl_HashTable Tcl_HashTable;
typedef struct Tcl_HashKeyType Tcl_HashKeyType;
typedef size_t (Tcl_HashKeyProc)(Tcl_HashTable *tablePtr, void *keyPtr);
typedef int (Tcl_CompareHashKeysProc)(void *keyPtr, Tcl_HashEntry *entryPtr);
typedef Tcl_HashEntry *(Tcl_AllocHashEntryProc)(Tcl_HashTable *tablePtr,
                                              void *keyPtr);
typedef void (Tcl_FreeHashEntryProc)(Tcl_HashEntry *entryPtr);

struct Tcl_HashEntry {
    Tcl_HashEntry *nextPtr;
    Tcl_HashTable *tablePtr;
    size_t hash;
    void *clientData;
    union {
        char *oneWordValue;
        Tcl_Obj *objPtr;
        int words[1];
        char string[1];
    } key;
};

struct Tcl_HashKeyType {
    int version;
    int flags;
    Tcl_HashKeyProc *hashKeyProc;
    Tcl_CompareHashKeysProc *compareKeysProc;
    Tcl_AllocHashEntryProc *allocEntryProc;
    Tcl_FreeHashEntryProc *freeEntryProc;
};

struct Tcl_HashTable {
    Tcl_HashEntry **buckets;
    Tcl_HashEntry *staticBuckets[TCL_SMALL_HASH_TABLE];
    Tcl_Size numBuckets;
    Tcl_Size numEntries;
    Tcl_Size rebuildSize;
    int keyType;
    const Tcl_HashKeyType *typePtr;
};

typedef struct Tcl_HashSearch {
    Tcl_HashTable *tablePtr;
    Tcl_Size nextIndex;
    Tcl_HashEntry *nextEntryPtr;
} Tcl_HashSearch;

#define Tcl_GetHashValue(entryPtr) ((entryPtr)->clientData)
#define Tcl_SetHashValue(entryPtr, value) ((entryPtr)->clientData = (void *)(value))
#define Tcl_GetHashKey(tablePtr, entryPtr)                                      \
    (((tablePtr)->keyType == TCL_ONE_WORD_KEYS ||                                \
      (tablePtr)->keyType == TCL_CUSTOM_PTR_KEYS) ?                              \
      (void *)(entryPtr)->key.oneWordValue : (void *)(entryPtr)->key.string)

void Tcl_InitHashTable(Tcl_HashTable *tablePtr, int keyType);
void Tcl_InitCustomHashTable(Tcl_HashTable *tablePtr, int keyType,
                             const Tcl_HashKeyType *typePtr);
void Tcl_InitObjHashTable(Tcl_HashTable *tablePtr);
void Tcl_DeleteHashTable(Tcl_HashTable *tablePtr);
void Tcl_DeleteHashEntry(Tcl_HashEntry *entryPtr);
Tcl_HashEntry *Tcl_CreateHashEntry(Tcl_HashTable *tablePtr, const void *key,
                                   int *newPtr);
Tcl_HashEntry *Tcl_AttemptCreateHashEntry(Tcl_HashTable *tablePtr,
                                          const void *key, int *newPtr);
Tcl_HashEntry *Tcl_FindHashEntry(Tcl_HashTable *tablePtr, const void *key);
Tcl_HashEntry *Tcl_FirstHashEntry(Tcl_HashTable *tablePtr, Tcl_HashSearch *searchPtr);
Tcl_HashEntry *Tcl_NextHashEntry(Tcl_HashSearch *searchPtr);
char *Tcl_HashStats(Tcl_HashTable *tablePtr);

typedef void (Tcl_InterpDeleteProc)(void *clientData, Tcl_Interp *interp);
void Tcl_SetAssocData(Tcl_Interp *interp, const char *name,
                      Tcl_InterpDeleteProc *proc, void *clientData);
void *Tcl_GetAssocData(Tcl_Interp *interp, const char *name,
                       Tcl_InterpDeleteProc **procPtr);
void Tcl_DeleteAssocData(Tcl_Interp *interp, const char *name);
void Tcl_CallWhenDeleted(Tcl_Interp *interp, Tcl_InterpDeleteProc *proc,
                         void *clientData);
void Tcl_DontCallWhenDeleted(Tcl_Interp *interp, Tcl_InterpDeleteProc *proc,
                             void *clientData);

int Tcl_PkgProvide(Tcl_Interp *interp, const char *name, const char *version);
int Tcl_PkgProvideEx(Tcl_Interp *interp, const char *name, const char *version,
                     const void *clientData);
const char *Tcl_PkgPresent(Tcl_Interp *interp, const char *name,
                           const char *version, int exact);
const char *Tcl_PkgPresentEx(Tcl_Interp *interp, const char *name,
                             const char *version, int exact, void *clientDataPtr);
const char *Tcl_PkgRequire(Tcl_Interp *interp, const char *name,
                           const char *version, int exact);
const char *Tcl_PkgRequireEx(Tcl_Interp *interp, const char *name,
                             const char *version, int exact, void *clientDataPtr);
int Tcl_PkgRequireProc(Tcl_Interp *interp, const char *name, Tcl_Size objc,
                       Tcl_Obj *const objv[], void *clientDataPtr);

#define TCL_DONT_WAIT (1 << 1)
#define TCL_WINDOW_EVENTS (1 << 2)
#define TCL_FILE_EVENTS (1 << 3)
#define TCL_TIMER_EVENTS (1 << 4)
#define TCL_IDLE_EVENTS (1 << 5)
#define TCL_ALL_EVENTS (~TCL_DONT_WAIT)

typedef struct Tcl_Event Tcl_Event;
typedef int (Tcl_EventProc)(Tcl_Event *evPtr, int flags);
typedef int (Tcl_EventDeleteProc)(Tcl_Event *evPtr, void *clientData);
typedef void (Tcl_IdleProc)(void *clientData);
typedef void (Tcl_TimerProc)(void *clientData);
typedef struct Tcl_TimerToken_ *Tcl_TimerToken;

struct Tcl_Event {
    Tcl_EventProc *proc;
    Tcl_Event *nextPtr;
};

typedef enum {
    TCL_QUEUE_TAIL,
    TCL_QUEUE_HEAD,
    TCL_QUEUE_MARK,
    TCL_QUEUE_ALERT_IF_EMPTY = 4
} Tcl_QueuePosition;

typedef struct Tcl_Time {
    long long sec;
    long usec;
} Tcl_Time;

void Tcl_GetTime(Tcl_Time *timePtr);
long long Tcl_GetMonotonicTime(void);
void Tcl_Sleep(int milliseconds);
void Tcl_SleepMicroSeconds(long long microseconds);
Tcl_TimerToken Tcl_CreateTimerHandler(int milliseconds, Tcl_TimerProc *proc,
                                      void *clientData);
Tcl_TimerToken Tcl_CreateTimerHandlerMicroSeconds(long long microseconds,
                                                  Tcl_TimerProc *proc, void *clientData);
void Tcl_DeleteTimerHandler(Tcl_TimerToken token);
void Tcl_DoWhenIdle(Tcl_IdleProc *proc, void *clientData);
void Tcl_CancelIdleCall(Tcl_IdleProc *proc, void *clientData);
void Tcl_QueueEvent(Tcl_Event *evPtr, int position);
void Tcl_DeleteEvents(Tcl_EventDeleteProc *proc, void *clientData);
int Tcl_ServiceEvent(int flags);
int Tcl_DoOneEvent(int flags);

#ifndef _WIN32
#define TCL_EXCEPTION (1 << 3)
typedef void (Tcl_FileProc)(void *clientData, int mask);
void Tcl_CreateFileHandler(int fd, int mask, Tcl_FileProc *proc, void *clientData);
void Tcl_DeleteFileHandler(int fd);
#endif

#endif /* XTL_TCL_UTIL_H */
