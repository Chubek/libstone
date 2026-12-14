#include "tcl.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t hash_bytes(const void *key, size_t length) {
    const unsigned char *bytes = key;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < length; i++) {
        hash ^= bytes[i];
        hash *= UINT64_C(1099511628211);
    }
    return (size_t)hash;
}

static size_t mix_hash(size_t hash) {
    uint64_t mixed = hash;
    mixed ^= mixed >> 33;
    mixed *= UINT64_C(0xff51afd7ed558ccd);
    mixed ^= mixed >> 33;
    return (size_t)mixed;
}

static size_t key_size(const Tcl_HashTable *tablePtr, const void *key) {
    if (tablePtr->keyType == TCL_STRING_KEYS) return strlen(key) + 1;
    return (size_t)tablePtr->keyType * sizeof(int);
}

static size_t hash_key(Tcl_HashTable *tablePtr, const void *key, size_t size) {
    const Tcl_HashKeyType *type = tablePtr->typePtr;
    if (type) {
        if (!type->hashKeyProc) return mix_hash((uintptr_t)key);
        size_t hash = type->hashKeyProc(tablePtr, (void *)key);
        return type->flags & TCL_HASH_KEY_RANDOMIZE_HASH ? mix_hash(hash) : hash;
    }
    if (tablePtr->keyType == TCL_ONE_WORD_KEYS) return mix_hash((uintptr_t)key);
    return hash_bytes(key, size);
}

static int hash_matches(Tcl_HashEntry *entry, const void *key, size_t size) {
    Tcl_HashTable *tablePtr = entry->tablePtr;
    const Tcl_HashKeyType *type = tablePtr->typePtr;
    if (type) {
        if (!type->compareKeysProc) return key == entry->key.oneWordValue;
        if ((type->flags & TCL_HASH_KEY_DIRECT_COMPARE) &&
            key == entry->key.oneWordValue)
            return 1;
        return type->compareKeysProc((void *)key, entry);
    }
    if (tablePtr->keyType == TCL_ONE_WORD_KEYS) return key == entry->key.oneWordValue;
    if (tablePtr->keyType == TCL_STRING_KEYS) return strcmp(key, entry->key.string) == 0;
    return memcmp(key, entry->key.words, size) == 0;
}

static void free_hash_entry(Tcl_HashEntry *entry) {
    const Tcl_HashKeyType *type = entry->tablePtr->typePtr;
    if (type && type->freeEntryProc) {
        type->freeEntryProc(entry);
    } else {
        Tcl_Free(entry);
    }
}

void Tcl_InitCustomHashTable(Tcl_HashTable *tablePtr, int keyType,
                             const Tcl_HashKeyType *typePtr) {
    if (typePtr && typePtr->version != TCL_HASH_KEY_TYPE_VERSION)
        Tcl_Panic("unsupported hash key type version %d", typePtr->version);
    if (keyType < TCL_CUSTOM_TYPE_KEYS || (!typePtr && keyType < 0))
        Tcl_Panic("invalid hash key type %d", keyType);
    if (keyType > 1 && (size_t)keyType > SIZE_MAX / sizeof(int))
        Tcl_Panic("hash key too large");

    memset(tablePtr, 0, sizeof(*tablePtr));
    tablePtr->buckets = tablePtr->staticBuckets;
    tablePtr->numBuckets = TCL_SMALL_HASH_TABLE;
    tablePtr->rebuildSize = 3 * TCL_SMALL_HASH_TABLE;
    tablePtr->keyType = keyType;
    tablePtr->typePtr = typePtr;
}

void Tcl_InitHashTable(Tcl_HashTable *tablePtr, int keyType) {
    Tcl_InitCustomHashTable(tablePtr, keyType, NULL);
}

static size_t hash_obj(Tcl_HashTable *tablePtr, void *key) {
    (void)tablePtr;
    Tcl_Size length;
    const char *bytes = Tcl_GetStringFromObj(key, &length);
    return hash_bytes(bytes, (size_t)length);
}

static int compare_objs(void *key, Tcl_HashEntry *entry) {
    Tcl_Size key_length, entry_length;
    const char *key_bytes = Tcl_GetStringFromObj(key, &key_length);
    const char *entry_bytes = Tcl_GetStringFromObj(entry->key.objPtr, &entry_length);
    return key_length == entry_length && memcmp(key_bytes, entry_bytes, (size_t)key_length) == 0;
}

static Tcl_HashEntry *alloc_obj_entry(Tcl_HashTable *tablePtr, void *key) {
    (void)tablePtr;
    Tcl_HashEntry *entry = Tcl_AttemptAlloc(sizeof(*entry));
    if (!entry) return NULL;
    entry->key.objPtr = key;
    entry->clientData = NULL;
    Tcl_IncrRefCount(entry->key.objPtr);
    return entry;
}

static void free_obj_entry(Tcl_HashEntry *entry) {
    Tcl_DecrRefCount(entry->key.objPtr);
    Tcl_Free(entry);
}

void Tcl_InitObjHashTable(Tcl_HashTable *tablePtr) {
    static const Tcl_HashKeyType type = {
        TCL_HASH_KEY_TYPE_VERSION, TCL_HASH_KEY_DIRECT_COMPARE,
        hash_obj, compare_objs, alloc_obj_entry, free_obj_entry
    };
    Tcl_InitCustomHashTable(tablePtr, TCL_CUSTOM_PTR_KEYS, &type);
}

static void grow_hash_table(Tcl_HashTable *tablePtr) {
    if (tablePtr->numBuckets > PTRDIFF_MAX / 4) return;
    Tcl_Size count = tablePtr->numBuckets * 4;
    if ((size_t)count > SIZE_MAX / sizeof(*tablePtr->buckets)) return;
    Tcl_HashEntry **buckets = calloc((size_t)count, sizeof(*buckets));
    if (!buckets) return;

    for (Tcl_Size i = 0; i < tablePtr->numBuckets; i++) {
        Tcl_HashEntry *entry = tablePtr->buckets[i];
        while (entry) {
            Tcl_HashEntry *next = entry->nextPtr;
            size_t index = entry->hash & ((size_t)count - 1);
            entry->nextPtr = buckets[index];
            buckets[index] = entry;
            entry = next;
        }
    }
    if (tablePtr->buckets != tablePtr->staticBuckets) Tcl_Free(tablePtr->buckets);
    tablePtr->buckets = buckets;
    tablePtr->numBuckets = count;
    tablePtr->rebuildSize = count <= PTRDIFF_MAX / 3 ? 3 * count : PTRDIFF_MAX;
}

static Tcl_HashEntry *hash_lookup(Tcl_HashTable *tablePtr, const void *key,
                                  int create, int *newPtr) {
    const Tcl_HashKeyType *type = tablePtr->typePtr;
    size_t size = (!type && tablePtr->keyType != TCL_ONE_WORD_KEYS)
                      ? key_size(tablePtr, key) : 0;
    size_t hash = hash_key(tablePtr, key, size);
    size_t index = hash & ((size_t)tablePtr->numBuckets - 1);
    if (newPtr) *newPtr = 0;
    for (Tcl_HashEntry *entry = tablePtr->buckets[index]; entry; entry = entry->nextPtr) {
        if (hash == entry->hash && hash_matches(entry, key, size)) return entry;
    }
    if (!create || tablePtr->numEntries == PTRDIFF_MAX) return NULL;

    Tcl_HashEntry *entry;
    if (type && type->allocEntryProc) {
        entry = type->allocEntryProc(tablePtr, (void *)key);
        if (!entry) return NULL;
    } else {
        if (size > SIZE_MAX - sizeof(*entry)) return NULL;
        entry = Tcl_AttemptAlloc(sizeof(*entry) + size);
        if (!entry) return NULL;
        if (size) {
            memcpy((char *)entry + offsetof(Tcl_HashEntry, key), key, size);
        } else {
            entry->key.oneWordValue = (char *)key;
        }
        entry->clientData = NULL;
    }

    entry->tablePtr = tablePtr;
    entry->hash = hash;
    entry->nextPtr = tablePtr->buckets[index];
    tablePtr->buckets[index] = entry;
    tablePtr->numEntries++;
    if (tablePtr->numEntries >= tablePtr->rebuildSize) grow_hash_table(tablePtr);
    if (newPtr) *newPtr = 1;
    return entry;
}

Tcl_HashEntry *Tcl_FindHashEntry(Tcl_HashTable *tablePtr, const void *key) {
    return hash_lookup(tablePtr, key, 0, NULL);
}

Tcl_HashEntry *Tcl_AttemptCreateHashEntry(Tcl_HashTable *tablePtr,
                                          const void *key, int *newPtr) {
    return hash_lookup(tablePtr, key, 1, newPtr);
}

Tcl_HashEntry *Tcl_CreateHashEntry(Tcl_HashTable *tablePtr, const void *key,
                                   int *newPtr) {
    Tcl_HashEntry *entry = Tcl_AttemptCreateHashEntry(tablePtr, key, newPtr);
    if (!entry) Tcl_Panic("unable to allocate hash table entry");
    return entry;
}

void Tcl_DeleteHashEntry(Tcl_HashEntry *entryPtr) {
    Tcl_HashTable *tablePtr = entryPtr->tablePtr;
    size_t index = entryPtr->hash & ((size_t)tablePtr->numBuckets - 1);
    Tcl_HashEntry **link = &tablePtr->buckets[index];
    while (*link && *link != entryPtr) link = &(*link)->nextPtr;
    if (!*link) Tcl_Panic("hash entry does not belong to its table");
    *link = entryPtr->nextPtr;
    tablePtr->numEntries--;
    free_hash_entry(entryPtr);
}

Tcl_HashEntry *Tcl_NextHashEntry(Tcl_HashSearch *searchPtr) {
    Tcl_HashTable *tablePtr = searchPtr->tablePtr;
    while (!searchPtr->nextEntryPtr && searchPtr->nextIndex < tablePtr->numBuckets)
        searchPtr->nextEntryPtr = tablePtr->buckets[searchPtr->nextIndex++];
    Tcl_HashEntry *entry = searchPtr->nextEntryPtr;
    if (entry) searchPtr->nextEntryPtr = entry->nextPtr;
    return entry;
}

Tcl_HashEntry *Tcl_FirstHashEntry(Tcl_HashTable *tablePtr, Tcl_HashSearch *searchPtr) {
    searchPtr->tablePtr = tablePtr;
    searchPtr->nextIndex = 0;
    searchPtr->nextEntryPtr = NULL;
    return Tcl_NextHashEntry(searchPtr);
}

void Tcl_DeleteHashTable(Tcl_HashTable *tablePtr) {
    for (Tcl_Size i = 0; i < tablePtr->numBuckets; i++) {
        while (tablePtr->buckets[i]) {
            Tcl_HashEntry *entry = tablePtr->buckets[i];
            tablePtr->buckets[i] = entry->nextPtr;
            free_hash_entry(entry);
        }
    }
    if (tablePtr->buckets != tablePtr->staticBuckets) Tcl_Free(tablePtr->buckets);
    memset(tablePtr, 0, sizeof(*tablePtr));
}

char *Tcl_HashStats(Tcl_HashTable *tablePtr) {
    size_t histogram[11] = {0};
    double lookups = 0.0;
    for (Tcl_Size i = 0; i < tablePtr->numBuckets; i++) {
        size_t length = 0;
        for (Tcl_HashEntry *entry = tablePtr->buckets[i]; entry; entry = entry->nextPtr)
            lookups += (double)++length;
        histogram[length < 10 ? length : 10]++;
    }

    char *result = Tcl_Alloc(1024);
    size_t written = (size_t)snprintf(result, 1024, "%td entries in table, %td buckets\n",
                                      tablePtr->numEntries, tablePtr->numBuckets);
    for (size_t i = 0; i < 10; i++) {
        written += (size_t)snprintf(result + written, 1024 - written,
                                    "number of buckets with %zu entries: %zu\n", i, histogram[i]);
    }
    snprintf(result + written, 1024 - written,
             "number of buckets with 10 or more entries: %zu\naverage search distance for entry: %.1f",
             histogram[10], tablePtr->numEntries ? lookups / (double)tablePtr->numEntries : 0.0);
    return result;
}
