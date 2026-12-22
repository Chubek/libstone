#include "xtl_dialect.h"
#include "../runtime/internal.h"

typedef struct Xtl_DialectEntry {
    struct Xtl_DialectEntry *next;
    char *name;
    Xtl_Dialect dialect;
    Xtl_DialectGrammar *grammar;
} Xtl_DialectEntry;

struct Xtl_DialectRegistry {
    Xtl_DialectEntry *entries;
};

static void FreeEntry(Xtl_DialectEntry *entry) {
    if (entry->grammar) Xtl_DialectGrammarFree(entry->grammar);
    dt_free((char *)entry->dialect.Grammar);
    dt_free((char *)entry->dialect.Summary);
    dt_free(entry->name);
    dt_free(entry);
}

Xtl_DialectRegistry *Xtl_DialectRegistryCreate(void) {
    return dt_calloc(1, sizeof(Xtl_DialectRegistry));
}

void Xtl_DialectRegistryFree(Xtl_DialectRegistry *registry) {
    if (!registry) return;
    while (registry->entries) {
        Xtl_DialectEntry *entry = registry->entries;
        registry->entries = entry->next;
        FreeEntry(entry);
    }
    dt_free(registry);
}

const Xtl_Dialect *Xtl_DialectRegistryLookup(const Xtl_DialectRegistry *registry,
                                            const char *name,
                                            const Xtl_DialectGrammar **grammarOut) {
    if (grammarOut) *grammarOut = NULL;
    if (!registry || !name) return NULL;
    for (const Xtl_DialectEntry *entry = registry->entries; entry; entry = entry->next) {
        if (strcmp(entry->name, name) == 0) {
            if (grammarOut) *grammarOut = entry->grammar;
            return &entry->dialect;
        }
    }
    return NULL;
}

int Xtl_DialectRegistryRegister(Xtl_Interp *interp, Xtl_DialectRegistry *registry,
                                const char *name, const Xtl_Dialect *dialect) {
    if (!registry || !name || !*name)
        return Xtl_SetError(interp, "dialect registration requires a registry and nonempty name");
    if (Xtl_DialectRegistryLookup(registry, name, NULL))
        return Xtl_SetError(interp, "dialect \"%s\" is already registered", name);
    if (!dialect || !dialect->Grammar || !dialect->Summary)
        return Xtl_SetError(interp, "dialect registration requires a grammar and summary");
    if (dialect->Type != XTL_DIALECT_EBNF)
        return Xtl_SetError(interp, "unsupported dialect type");
    if (strstr(dialect->Grammar, "\xc0\x80") || strstr(dialect->Summary, "\xc0\x80"))
        return Xtl_SetError(interp, "dialect fields must not contain NUL bytes");

    Xtl_DialectEntry *entry = dt_calloc(1, sizeof(*entry));
    if (!entry) return Xtl_SetError(interp, "out of memory registering dialect");
    entry->name = dt_strdup(name);
    entry->dialect.Grammar = dt_strdup(dialect->Grammar);
    entry->dialect.Summary = dt_strdup(dialect->Summary);
    entry->dialect.Type = dialect->Type;
    if (!entry->name || !entry->dialect.Grammar || !entry->dialect.Summary) {
        FreeEntry(entry);
        return Xtl_SetError(interp, "out of memory registering dialect");
    }
    if (Xtl_DialectCompile(interp, &entry->dialect, &entry->grammar) != XTL_OK) {
        FreeEntry(entry);
        return XTL_ERROR;
    }

    entry->next = registry->entries;
    registry->entries = entry;
    return XTL_OK;
}

int Xtl_DialectRegistryUnregister(Xtl_Interp *interp, Xtl_DialectRegistry *registry,
                                  const char *name) {
    if (!registry || !name || !*name)
        return Xtl_SetError(interp, "dialect removal requires a registry and nonempty name");

    Xtl_DialectEntry **link = &registry->entries;
    while (*link && strcmp((*link)->name, name) != 0) link = &(*link)->next;
    if (!*link) return Xtl_SetError(interp, "dialect \"%s\" is not registered", name);

    Xtl_DialectEntry *entry = *link;
    *link = entry->next;
    FreeEntry(entry);
    return XTL_OK;
}
