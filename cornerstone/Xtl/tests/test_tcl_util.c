#include <tcl.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);      \
            exit(EXIT_FAILURE);                                                 \
        }                                                                       \
    } while (0)

static void check_dstring(Tcl_Interp *interp) {
    char *bytes = Tcl_Realloc(NULL, 4);
    memcpy(bytes, "a\0b", 4);
    bytes = Tcl_AttemptRealloc(bytes, 32);
    CHECK(bytes && memcmp(bytes, "a\0b", 4) == 0);
    CHECK(Tcl_AttemptAlloc(SIZE_MAX) == NULL);
    CHECK(Tcl_AttemptRealloc(bytes, SIZE_MAX) == NULL);
    CHECK(memcmp(bytes, "a\0b", 4) == 0);

    Tcl_DString ds;
    Tcl_DStringInit(&ds);
    Tcl_DStringAppend(&ds, bytes, 3);
    Tcl_Free(bytes);
    Tcl_DStringSetLength(&ds, TCL_DSTRING_STATIC_SIZE - 1);
    memset(Tcl_DStringValue(&ds) + 3, 'x', (size_t)Tcl_DStringLength(&ds) - 3);
    Tcl_DStringAppend(&ds, Tcl_DStringValue(&ds), 3);
    CHECK(Tcl_DStringLength(&ds) == TCL_DSTRING_STATIC_SIZE + 2);
    CHECK(memcmp(Tcl_DStringValue(&ds) + TCL_DSTRING_STATIC_SIZE - 1, "a\0b", 4) == 0);
    Tcl_DStringSetLength(&ds, 3);
    Tcl_DStringResult(interp, &ds);
    CHECK(Tcl_DStringLength(&ds) == 0);
    Tcl_DStringAppend(&ds, "stale", -1);
    Tcl_DStringGetResult(interp, &ds);
    CHECK(Tcl_DStringLength(&ds) == 3 && memcmp(Tcl_DStringValue(&ds), "a\0b", 4) == 0);
    CHECK(strcmp(Tcl_GetStringResult(interp), "") == 0);

    Tcl_DStringSetLength(&ds, 0);
    Tcl_DStringAppendElement(&ds, "#first");
    Tcl_DStringAppendElement(&ds, "#second");
    Tcl_DStringStartSublist(&ds);
    Tcl_DStringAppendElement(&ds, "a b");
    Tcl_DStringAppendElement(&ds, "}");
    Tcl_DStringAppendElement(&ds, "");
    Tcl_DStringEndSublist(&ds);
    Tcl_Obj *result = Tcl_DStringToObj(&ds);
    CHECK(Tcl_DStringLength(&ds) == 0);
    const char **outer, **inner;
    Tcl_Size length;
    CHECK(Tcl_SplitList(interp, Tcl_GetString(result), &length, &outer) == TCL_OK);
    CHECK(length == 3 && strcmp(outer[0], "#first") == 0 && strcmp(outer[1], "#second") == 0);
    CHECK(Tcl_SplitList(interp, outer[2], &length, &inner) == TCL_OK);
    CHECK(length == 3 && strcmp(inner[0], "a b") == 0 && strcmp(inner[1], "}") == 0);
    CHECK(strcmp(inner[2], "") == 0);
    Tcl_Free(inner);
    Tcl_Free(outer);
    Tcl_DecrRefCount(result);
    Tcl_DStringFree(&ds);
    Tcl_DStringAppend(&ds, "{a b}", -1);
    Tcl_DStringAppendElement(&ds, Tcl_DStringValue(&ds) + 1);
    CHECK(Tcl_SplitList(interp, Tcl_DStringValue(&ds), &length, &outer) == TCL_OK);
    CHECK(length == 2 && strcmp(outer[0], "a b") == 0 && strcmp(outer[1], "a b}") == 0);
    Tcl_Free(outer);
    Tcl_DStringFree(&ds);
}

static size_t hash_custom_key(Tcl_HashTable *table, void *key) {
    (void)table;
    return (size_t)*(int *)key;
}

static int compare_custom_key(void *key, Tcl_HashEntry *entry) {
    return *(int *)key == entry->key.words[0];
}

static Tcl_HashEntry *alloc_custom_key(Tcl_HashTable *table, void *key) {
    if (*(int *)key == -1) return NULL;
    Tcl_HashEntry *entry = Tcl_Alloc(sizeof(*entry));
    entry->key.words[0] = *(int *)key;
    entry->clientData = table;
    return entry;
}

static unsigned freed_custom_keys;

static void free_custom_key(Tcl_HashEntry *entry) {
    freed_custom_keys++;
    Tcl_Free(entry);
}

static void check_hash(void) {
    Tcl_HashTable table;
    Tcl_InitHashTable(&table, TCL_STRING_KEYS);
    Tcl_HashEntry *first = NULL;
    for (unsigned i = 0; i < 128; i++) {
        char key[24];
        int is_new;
        snprintf(key, sizeof(key), "string-key-%u", i);
        Tcl_HashEntry *entry = Tcl_CreateHashEntry(&table, key, &is_new);
        CHECK(is_new && Tcl_GetHashValue(entry) == NULL);
        CHECK(strcmp(Tcl_GetHashKey(&table, entry), key) == 0);
        Tcl_SetHashValue(entry, (uintptr_t)(i + 1));
        if (i == 0) first = entry;
    }
    int is_new;
    CHECK(Tcl_CreateHashEntry(&table, "string-key-0", &is_new) == first && !is_new);
    CHECK((uintptr_t)Tcl_GetHashValue(first) == 1);
    char *stats = Tcl_HashStats(&table);
    CHECK(strstr(stats, "128 entries") != NULL);
    Tcl_Free(stats);
    Tcl_HashSearch search;
    Tcl_HashEntry *entry = Tcl_FirstHashEntry(&table, &search);
    unsigned deleted = 0;
    while (entry) {
        Tcl_DeleteHashEntry(entry);
        deleted++;
        entry = Tcl_NextHashEntry(&search);
    }
    CHECK(deleted == 128 && !Tcl_FindHashEntry(&table, "string-key-0"));
    Tcl_DeleteHashTable(&table);

    Tcl_InitHashTable(&table, TCL_ONE_WORD_KEYS);
    entry = Tcl_CreateHashEntry(&table, NULL, NULL);
    CHECK(Tcl_FindHashEntry(&table, NULL) == entry && Tcl_GetHashKey(&table, entry) == NULL);
    Tcl_DeleteHashTable(&table);

    Tcl_InitHashTable(&table, 3);
    int words[] = {7, 8, 9};
    entry = Tcl_CreateHashEntry(&table, words, NULL);
    words[0] = 0;
    CHECK(!Tcl_FindHashEntry(&table, words));
    words[0] = 7;
    CHECK(Tcl_FindHashEntry(&table, words) == entry);
    Tcl_DeleteHashTable(&table);

    const Tcl_HashKeyType custom = {
        TCL_HASH_KEY_TYPE_VERSION, TCL_HASH_KEY_RANDOMIZE_HASH | TCL_HASH_KEY_SYSTEM_HASH,
        hash_custom_key, compare_custom_key, alloc_custom_key, free_custom_key
    };
    Tcl_InitCustomHashTable(&table, TCL_CUSTOM_TYPE_KEYS, &custom);
    int key = 7;
    entry = Tcl_AttemptCreateHashEntry(&table, &key, &is_new);
    CHECK(entry && is_new && Tcl_GetHashValue(entry) == &table);
    int same_key = 7;
    CHECK(Tcl_FindHashEntry(&table, &same_key) == entry);
    int rejected = -1;
    CHECK(!Tcl_AttemptCreateHashEntry(&table, &rejected, &is_new));
    Tcl_DeleteHashTable(&table);
    CHECK(freed_custom_keys == 1);

    Tcl_InitObjHashTable(&table);
    Tcl_Obj *object = Tcl_NewStringObj("a\0b", 3);
    Tcl_Obj *equivalent = Tcl_NewStringObj("a\0b", 3);
    Tcl_Obj *different = Tcl_NewStringObj("a\0c", 3);
    entry = Tcl_CreateHashEntry(&table, object, &is_new);
    CHECK(is_new && Tcl_GetHashKey(&table, entry) == object);
    CHECK(Tcl_CreateHashEntry(&table, equivalent, &is_new) == entry && !is_new);
    CHECK(!Tcl_FindHashEntry(&table, different));
    Tcl_DecrRefCount(equivalent);
    Tcl_DecrRefCount(different);
    Tcl_DeleteHashTable(&table);
}

static void count_deletion(void *client_data, Tcl_Interp *interp) {
    CHECK(strcmp(Tcl_GetStringResult(interp), "alive") == 0);
    ++*(int *)client_data;
}

static void reenter_deletion(void *client_data, Tcl_Interp *interp) {
    Tcl_DeleteInterp(interp);
    Tcl_SetAssocData(interp, "registered-in-callback", count_deletion, client_data);
}

static void check_assoc(Tcl_Interp *interp) {
    int replaced = 0, explicit = 0, implicit = 0, cancelled = 0, registered = 0;
    Tcl_SetObjResult(interp, Tcl_NewStringObj("alive", -1));
    Tcl_SetAssocData(interp, "extension", count_deletion, &replaced);
    Tcl_SetAssocData(interp, "extension", count_deletion, &explicit);
    Tcl_InterpDeleteProc *proc = NULL;
    CHECK(Tcl_GetAssocData(interp, "extension", &proc) == &explicit);
    CHECK(proc == count_deletion && replaced == 0);
    Tcl_DeleteAssocData(interp, "extension");
    Tcl_DeleteAssocData(interp, "extension");
    CHECK(explicit == 1 && !Tcl_GetAssocData(interp, "extension", NULL));

    Tcl_SetAssocData(interp, "still-present", count_deletion, &implicit);
    Tcl_CallWhenDeleted(interp, reenter_deletion, &registered);
    Tcl_CallWhenDeleted(interp, count_deletion, &cancelled);
    Tcl_DontCallWhenDeleted(interp, count_deletion, &cancelled);
    Tcl_DeleteInterp(interp);
    CHECK(implicit == 1 && registered == 1 && cancelled == 0 && replaced == 0);
}

int main(void) {
    Tcl_Interp *interp = Tcl_CreateInterp();
    CHECK(interp);
    check_dstring(interp);
    check_hash();
    check_assoc(interp);
    return EXIT_SUCCESS;
}
