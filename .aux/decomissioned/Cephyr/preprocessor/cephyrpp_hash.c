/*
 * cephyrpp_hash.c — Hash Table for Macro Storage
 * ===========================================
 *
 * Uses XXH64 from xxHash for fast string hashing.  The table is a
 * simple chained-bucket design.  Collisions are resolved by linked
 * lists.  Each entry stores a precomputed hash for fast comparison
 * before falling back to strcmp.
 *
 * Dependencies: xxhash.h  (XXH64)
 */

#include "cephyrpp_priv.h"
#define XXH_INLINE_ALL
#include "xxhash.h"
#include <stdlib.h>
#include <string.h>

/* ── internal helpers ──────────────────────────────────────────────── */

static uint64_t cephyrpp_hash_key(const char *key, size_t len, uint64_t seed)
{
    return XXH64(key, len, seed);
}

static cephyrpp_hash_entry_t *cephyrpp_entry_create(const char *key, uint64_t hash,
                                               cephyrpp_macro_t *macro)
{
    cephyrpp_hash_entry_t *e = malloc(sizeof(*e));
    if (!e) return NULL;
    e->key   = strdup(key);
    e->hash  = hash;
    e->macro = macro;
    e->next  = NULL;
    if (!e->key) { free(e); return NULL; }
    return e;
}

static void cephyrpp_entry_destroy(cephyrpp_hash_entry_t *e)
{
    if (!e) return;
    free(e->key);
    cephyrpp_macro_free(e->macro);
    free(e);
}

/* ── public API ────────────────────────────────────────────────────── */

cephyrpp_hash_t *cephyrpp_hash_create(size_t nbuckets, uint64_t seed)
{
    cephyrpp_hash_t *ht = calloc(1, sizeof(*ht));
    if (!ht) return NULL;

    if (nbuckets < 16) nbuckets = 16;
    ht->buckets = calloc(nbuckets, sizeof(cephyrpp_hash_entry_t *));
    if (!ht->buckets) { free(ht); return NULL; }

    ht->nbuckets = nbuckets;
    ht->count    = 0;
    ht->seed     = seed;
    return ht;
}

void cephyrpp_hash_destroy(cephyrpp_hash_t *ht)
{
    size_t i;
    if (!ht) return;
    for (i = 0; i < ht->nbuckets; i++) {
        cephyrpp_hash_entry_t *e = ht->buckets[i];
        while (e) {
            cephyrpp_hash_entry_t *next = e->next;
            cephyrpp_entry_destroy(e);
            e = next;
        }
    }
    free(ht->buckets);
    free(ht);
}

cephyrpp_macro_t *cephyrpp_hash_get(cephyrpp_hash_t *ht, const char *key)
{
    uint64_t hash;
    size_t bucket;
    cephyrpp_hash_entry_t *e;

    if (!ht || !key) return NULL;

    hash   = cephyrpp_hash_key(key, strlen(key), ht->seed);
    bucket = hash % ht->nbuckets;

    for (e = ht->buckets[bucket]; e; e = e->next) {
        if (e->hash == hash && strcmp(e->key, key) == 0)
            return e->macro;
    }
    return NULL;
}

int cephyrpp_hash_put(cephyrpp_hash_t *ht, const char *key, cephyrpp_macro_t *macro)
{
    uint64_t hash;
    size_t bucket;
    cephyrpp_hash_entry_t *e;

    if (!ht || !key) return -1;
    if (!macro) return -1;
    if (!macro->name) {
        macro->name = strdup(key);
        if (!macro->name) {
            cephyrpp_macro_free(macro);
            return -1;
        }
    }

    hash   = cephyrpp_hash_key(key, strlen(key), ht->seed);
    bucket = hash % ht->nbuckets;

    /* check if key already exists */
    for (e = ht->buckets[bucket]; e; e = e->next) {
        if (e->hash == hash && strcmp(e->key, key) == 0) {
            /* replace existing macro */
            cephyrpp_macro_free(e->macro);
            e->macro = macro;
            return 0;
        }
    }

    /* insert new entry */
    e = cephyrpp_entry_create(key, hash, macro);
    if (!e) {
        cephyrpp_macro_free(macro);
        return -1;
    }

    e->next = ht->buckets[bucket];
    ht->buckets[bucket] = e;
    ht->count++;
    return 0;
}

int cephyrpp_hash_del(cephyrpp_hash_t *ht, const char *key)
{
    uint64_t hash;
    size_t bucket;
    cephyrpp_hash_entry_t *prev, *e;

    if (!ht || !key) return 0;

    hash   = cephyrpp_hash_key(key, strlen(key), ht->seed);
    bucket = hash % ht->nbuckets;

    prev = NULL;
    for (e = ht->buckets[bucket]; e; prev = e, e = e->next) {
        if (e->hash == hash && strcmp(e->key, key) == 0) {
            if (prev)
                prev->next = e->next;
            else
                ht->buckets[bucket] = e->next;
            cephyrpp_entry_destroy(e);
            ht->count--;
            return 1;
        }
    }
    return 0;
}
