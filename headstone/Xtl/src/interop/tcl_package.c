#include "tcl.h"
#include "internal.h"

#include <stdint.h>

typedef struct {
    const char *text;
    size_t length;
    int stable;
} Version;

typedef struct {
    Version min;
    Version max;
    int same_major;
    int exact;
} Requirement;

struct AvailablePackage {
    struct AvailablePackage *next;
    char *version;
    Tcl_Obj *script;
};

struct Package {
    char *version;
    const void *data;
    struct AvailablePackage *available;
};

struct PackageLoad {
    const char *name;
    struct PackageLoad *previous;
};

struct Xtl_TclPackages {
    Tcl_HashTable table;
    Tcl_Obj *unknown;
    struct PackageLoad *loading;
    int prefer_latest;
};

static int digit(char c) {
    return c >= '0' && c <= '9';
}

static int read_version(const char *text, size_t length, Version *version) {
    const char *metadata = memchr(text, '+', length);
    if (metadata) length = (size_t)(metadata - text);
    const char *end = text + length;
    int stable = 1;
    for (const char *p = text;; p++) {
        if (p == end || !digit(*p)) return 0;
        do {
            p++;
        } while (p != end && digit(*p));
        if (p == end) break;
        if (*p == '.') continue;
        if (!stable || (*p != 'a' && *p != 'b')) return 0;
        stable = 0;
    }
    *version = (Version){text, length, stable};
    return 1;
}

static int get_version(Tcl_Interp *interp, const char *text, Version *version) {
    if (read_version(text, strlen(text), version)) return TCL_OK;
    Tcl_SetErrorCode(interp, "TCL", "VALUE", "VERSION", NULL);
    return Xtl_SetError(interp, "expected version number but got \"%s\"", text);
}

/* Numeric components are compared as decimal spans to avoid overflow.
 * Stage tokens sort before zero: alpha < beta < final. */
typedef struct {
    const char *digits;
    size_t length;
    int stage;
} Component;

typedef struct {
    const char *next;
    const char *end;
    int pad_alpha;
} VersionIterator;

static Component next_component(VersionIterator *it) {
    if (it->next == it->end) {
        int stage = it->pad_alpha ? -2 : 0;
        it->pad_alpha = 0;
        return (Component){NULL, 0, stage};
    }
    if (*it->next == '.') it->next++;
    if (*it->next == 'a' || *it->next == 'b')
        return (Component){NULL, 0, *it->next++ == 'a' ? -2 : -1};

    while (it->next != it->end && *it->next == '0') it->next++;
    const char *start = it->next;
    while (it->next != it->end && digit(*it->next)) it->next++;
    return (Component){start, (size_t)(it->next - start), 0};
}

static int compare_component(Component a, Component b) {
    if (a.stage != b.stage) return a.stage < b.stage ? -1 : 1;
    if (a.length != b.length) return a.length < b.length ? -1 : 1;
    if (a.length == 0) return 0;
    int cmp = memcmp(a.digits, b.digits, a.length);
    return (cmp > 0) - (cmp < 0);
}

static int compare_versions(Version a, int pad_a, Version b, int pad_b) {
    VersionIterator ai = {a.text, a.text + a.length, pad_a};
    VersionIterator bi = {b.text, b.text + b.length, pad_b};
    while (ai.next != ai.end || bi.next != bi.end || ai.pad_alpha || bi.pad_alpha) {
        int cmp = compare_component(next_component(&ai), next_component(&bi));
        if (cmp) return cmp;
    }
    return 0;
}

static int read_requirement(Tcl_Interp *interp, const char *text, Requirement *req) {
    const char *dash = strchr(text, '-');
    *req = (Requirement){0};
    req->same_major = !dash;
    if (!dash) return get_version(interp, text, &req->min);
    if (read_version(text, (size_t)(dash - text), &req->min) &&
        (!dash[1] || read_version(dash + 1, strlen(dash + 1), &req->max))) {
        req->exact = req->max.text && compare_versions(req->min, 0, req->max, 0) == 0;
        return TCL_OK;
    }
    Tcl_SetErrorCode(interp, "TCL", "VALUE", "VERSIONRANGE", NULL);
    return Xtl_SetError(interp, "expected version range but got \"%s\"", text);
}

static int satisfies(Version have, const Requirement *req) {
    if (req->exact) return compare_versions(have, 0, req->min, 0) == 0;
    if (req->same_major) {
        VersionIterator hi = {have.text, have.text + have.length, 0};
        VersionIterator ri = {req->min.text, req->min.text + req->min.length, 0};
        if (compare_component(next_component(&hi), next_component(&ri)) != 0) return 0;
    }
    return compare_versions(have, 0, req->min, 1) >= 0 &&
           (!req->max.text || compare_versions(have, 0, req->max, 1) < 0);
}

static int matches(Version version, Tcl_Size count, const Requirement *requirements) {
    if (!count) return 1;
    for (Tcl_Size i = 0; i < count; i++) {
        if (satisfies(version, &requirements[i])) return 1;
    }
    return 0;
}

static struct Xtl_TclPackages *packages(Tcl_Interp *interp) {
    if (!interp->tclPackages) {
        struct Xtl_TclPackages *state = Tcl_Alloc(sizeof(*state));
        *state = (struct Xtl_TclPackages){0};
        Tcl_InitHashTable(&state->table, TCL_STRING_KEYS);
        state->prefer_latest = getenv("TCL_PKG_PREFER_LATEST") != NULL ||
                               strpbrk(TCL_PATCH_LEVEL, "ab") != NULL;
        interp->tclPackages = state;
    }
    return interp->tclPackages;
}

static struct Package *find_package(struct Xtl_TclPackages *state,
                                    const char *name, int create) {
    if (!create) {
        Tcl_HashEntry *entry = Tcl_FindHashEntry(&state->table, name);
        return entry ? Tcl_GetHashValue(entry) : NULL;
    }
    int created;
    Tcl_HashEntry *entry = Tcl_CreateHashEntry(&state->table, name, &created);
    if (created) {
        struct Package *package = Tcl_Alloc(sizeof(*package));
        *package = (struct Package){0};
        Tcl_SetHashValue(entry, package);
    }
    return Tcl_GetHashValue(entry);
}

static char *copy_string(const char *string) {
    size_t length = strlen(string) + 1;
    return memcpy(Tcl_Alloc(length), string, length);
}

static void clear_provided(struct Package *package) {
    Tcl_Free(package->version);
    package->version = NULL;
    package->data = NULL;
}

static void free_package(struct Package *package) {
    clear_provided(package);
    while (package->available) {
        struct AvailablePackage *available = package->available;
        package->available = available->next;
        Tcl_DecrRefCount(available->script);
        Tcl_Free(available->version);
        Tcl_Free(available);
    }
    Tcl_Free(package);
}

void Xtl_TclPackageFree(Xtl_Interp *interp) {
    struct Xtl_TclPackages *state = interp->tclPackages;
    if (!state) return;
    Tcl_HashSearch search;
    for (Tcl_HashEntry *entry = Tcl_FirstHashEntry(&state->table, &search); entry;
         entry = Tcl_NextHashEntry(&search)) {
        free_package(Tcl_GetHashValue(entry));
    }
    Tcl_DeleteHashTable(&state->table);
    if (state->unknown) Tcl_DecrRefCount(state->unknown);
    Tcl_Free(state);
    interp->tclPackages = NULL;
}

int Tcl_PkgProvideEx(Tcl_Interp *interp, const char *name, const char *version,
                     const void *clientData) {
    struct Package *package = find_package(packages(interp), name, 1);
    if (package->version) {
        Version current, supplied;
        if (get_version(interp, package->version, &current) != TCL_OK ||
            get_version(interp, version, &supplied) != TCL_OK) return TCL_ERROR;
        if (compare_versions(current, 0, supplied, 0) != 0) {
            Tcl_SetErrorCode(interp, "TCL", "PACKAGE", "VERSIONCONFLICT", NULL);
            return Xtl_SetError(interp,
                "conflicting versions provided for package \"%s\": %s, then %s",
                name, package->version, version);
        }
    } else {
        package->version = copy_string(version);
    }
    if (clientData) package->data = clientData;
    return TCL_OK;
}

int Tcl_PkgProvide(Tcl_Interp *interp, const char *name, const char *version) {
    return Tcl_PkgProvideEx(interp, name, version, NULL);
}

static struct AvailablePackage *choose_package(struct Xtl_TclPackages *state,
        const struct Package *package, Tcl_Size count, const Requirement *requirements) {
    struct AvailablePackage *best = NULL;
    Version best_version = {0};
    if (!package) return NULL;
    for (struct AvailablePackage *candidate = package->available; candidate;
         candidate = candidate->next) {
        Version version;
        read_version(candidate->version, strlen(candidate->version), &version);
        if (!matches(version, count, requirements)) continue;
        if (best) {
            if (!state->prefer_latest && version.stable != best_version.stable) {
                if (!version.stable) continue;
            } else if (compare_versions(version, 0, best_version, 0) <= 0) {
                continue;
            }
        }
        best = candidate;
        best_version = version;
    }
    return best;
}

static int eval_ifneeded(Tcl_Interp *interp, struct Xtl_TclPackages *state,
                          const char *name, struct AvailablePackage *candidate) {
    char *version = copy_string(candidate->version);
    Tcl_Obj *script = candidate->script;
    Tcl_IncrRefCount(script);
    int code = Tcl_EvalObjEx(interp, script, TCL_EVAL_GLOBAL);
    Tcl_DecrRefCount(script);
    struct Package *package = find_package(state, name, 0);
    if (code == TCL_OK) {
        if (!package || !package->version) {
            Tcl_SetErrorCode(interp, "TCL", "PACKAGE", "UNPROVIDED", NULL);
            code = Xtl_SetError(interp,
                "attempt to provide package %s %s failed: no version of package %s provided",
                name, version, name);
        } else {
            Version intended, provided;
            if (get_version(interp, package->version, &provided) != TCL_OK ||
                get_version(interp, version, &intended) != TCL_OK) {
                code = TCL_ERROR;
            } else if (compare_versions(intended, 0, provided, 0) != 0) {
                Tcl_SetErrorCode(interp, "TCL", "PACKAGE", "WRONGPROVIDE", NULL);
                code = Xtl_SetError(interp,
                    "attempt to provide package %s %s failed: package %s %s provided instead",
                    name, version, name, package->version);
            }
        }
    }
    if (code != TCL_OK && package) clear_provided(package);
    Tcl_Free(version);
    return code;
}

static int eval_unknown(Tcl_Interp *interp, struct Xtl_TclPackages *state,
                         const char *name, Tcl_Size count, Tcl_Obj *const *objv) {
    Tcl_DString command;
    Tcl_DStringInit(&command);
    Tcl_Size length;
    const char *prefix = Tcl_GetStringFromObj(state->unknown, &length);
    Tcl_DStringAppend(&command, prefix, length);
    Tcl_DStringAppendElement(&command, name);
    for (Tcl_Size i = 0; i < count; i++)
        Tcl_DStringAppendElement(&command, Tcl_GetString(objv[i]));
    int code = Tcl_EvalEx(interp, command.string, command.length, TCL_EVAL_GLOBAL);
    Tcl_DStringFree(&command);
    return code;
}

static int load_package(Tcl_Interp *interp, struct Xtl_TclPackages *state,
        const char *name, Tcl_Size count, Tcl_Obj *const *objv, const Requirement *requirements) {
    for (struct PackageLoad *p = state->loading; p; p = p->previous) {
        if (strcmp(p->name, name) == 0) {
            Tcl_SetErrorCode(interp, "TCL", "PACKAGE", "CIRCULARITY", NULL);
            return Xtl_SetError(interp, "circular package dependency: attempt to provide %s", name);
        }
    }

    struct PackageLoad load = {name, state->loading};
    state->loading = &load;
    struct Package *package = find_package(state, name, 0);
    struct AvailablePackage *candidate = choose_package(state, package, count, requirements);
    int code = TCL_OK;
    if (!candidate && state->unknown) {
        code = eval_unknown(interp, state, name, count, objv);
        package = find_package(state, name, 0);
        if (code == TCL_OK && (!package || !package->version))
            candidate = choose_package(state, package, count, requirements);
    }
    if (code == TCL_OK && candidate)
        code = eval_ifneeded(interp, state, name, candidate);
    state->loading = load.previous;
    return code;
}

static void append_requirements(Tcl_DString *message, Tcl_Size count,
                                Tcl_Obj *const *objv, int show_exact) {
    for (Tcl_Size i = 0; i < count; i++) {
        Tcl_Size length;
        const char *text = Tcl_GetStringFromObj(objv[i], &length);
        Tcl_Size middle = length / 2;
        if (show_exact && (length % 2) && text[middle] == '-' &&
            memcmp(text, text + middle + 1, (size_t)middle) == 0) {
            Tcl_DStringAppend(message, " exactly ", 9);
            Tcl_DStringAppend(message, text, middle);
        } else {
            Tcl_DStringAppend(message, " ", 1);
            Tcl_DStringAppend(message, text, length);
        }
    }
}

static const char *lookup_package(Tcl_Interp *interp, const char *name, Tcl_Size count,
        Tcl_Obj *const *objv, int may_load, void *clientDataPtr) {
    if (count < 0 || (size_t)count > SIZE_MAX / sizeof(Requirement)) return NULL;
    Requirement one;
    Requirement *requirements = count <= 1 ? &one : Tcl_Alloc((size_t)count * sizeof(one));
    const char *result = NULL;
    for (Tcl_Size i = 0; i < count; i++) {
        if (read_requirement(interp, Tcl_GetString(objv[i]), &requirements[i]) != TCL_OK)
            goto done;
    }
    struct Xtl_TclPackages *state = packages(interp);
    struct Package *package = find_package(state, name, 0);
    if ((!package || !package->version) && may_load) {
        if (load_package(interp, state, name, count, objv, requirements) != TCL_OK) goto done;
        package = find_package(state, name, 0);
    }
    if (Tcl_InterpDeleted(interp)) goto done;
    if (!package || !package->version) {
        Tcl_DString message;
        Tcl_DStringInit(&message);
        if (may_load) {
            Tcl_SetErrorCode(interp, "TCL", "PACKAGE", "UNFOUND", NULL);
            Tcl_DStringAppend(&message, "can't find package ", -1);
        } else {
            Tcl_SetErrorCode(interp, "TCL", "LOOKUP", "PACKAGE", name, NULL);
            Tcl_DStringAppend(&message, "package ", -1);
        }
        Tcl_DStringAppend(&message, name, -1);
        append_requirements(&message, count, objv, may_load);
        if (!may_load) Tcl_DStringAppend(&message, " is not present", -1);
        Tcl_DStringResult(interp, &message);
        goto done;
    }
    Version version = {0};
    if (count && get_version(interp, package->version, &version) != TCL_OK) goto done;
    if (!matches(version, count, requirements)) {
        Tcl_SetErrorCode(interp, "TCL", "PACKAGE", "VERSIONCONFLICT", NULL);
        Tcl_DString message;
        Tcl_DStringInit(&message);
        Tcl_DStringAppend(&message, "version conflict for package \"", -1);
        Tcl_DStringAppend(&message, name, -1);
        Tcl_DStringAppend(&message, "\": have ", -1);
        Tcl_DStringAppend(&message, package->version, -1);
        Tcl_DStringAppend(&message, ", need", -1);
        append_requirements(&message, count, objv, 1);
        Tcl_DStringResult(interp, &message);
        goto done;
    }
    if (clientDataPtr) memcpy(clientDataPtr, &package->data, sizeof(package->data));
    result = package->version;
done:
    if (requirements != &one) Tcl_Free(requirements);
    return result;
}

static int legacy_requirement(Tcl_Interp *interp, const char *version, int exact,
                               Tcl_Obj **requirement) {
    *requirement = NULL;
    if (!version) return TCL_OK;
    if (exact) {
        Version parsed;
        if (get_version(interp, version, &parsed) != TCL_OK) return TCL_ERROR;
        Tcl_DString range;
        Tcl_DStringInit(&range);
        Tcl_DStringAppend(&range, version, -1);
        Tcl_DStringAppend(&range, "-", 1);
        Tcl_DStringAppend(&range, version, -1);
        *requirement = Tcl_DStringToObj(&range);
    } else {
        *requirement = Tcl_NewStringObj(version, -1);
    }
    Tcl_IncrRefCount(*requirement);
    return TCL_OK;
}

static const char *lookup_legacy(Tcl_Interp *interp, const char *name, const char *version,
                                 int exact, int may_load, void *clientDataPtr) {
    Tcl_Obj *requirement;
    if (legacy_requirement(interp, version, exact, &requirement) != TCL_OK) return NULL;
    char *owned_name = copy_string(name);
    Tcl_Preserve(interp);
    const char *result = lookup_package(interp, owned_name, requirement != NULL,
                                        &requirement, may_load, clientDataPtr);
    if (result && may_load) Tcl_ResetResult(interp);
    Tcl_Release(interp);
    Tcl_Free(owned_name);
    if (requirement) Tcl_DecrRefCount(requirement);
    return result;
}

const char *Tcl_PkgPresentEx(Tcl_Interp *interp, const char *name, const char *version,
                             int exact, void *clientDataPtr) {
    return lookup_legacy(interp, name, version, exact, 0, clientDataPtr);
}

const char *Tcl_PkgPresent(Tcl_Interp *interp, const char *name, const char *version, int exact) {
    return Tcl_PkgPresentEx(interp, name, version, exact, NULL);
}

const char *Tcl_PkgRequireEx(Tcl_Interp *interp, const char *name, const char *version,
                             int exact, void *clientDataPtr) {
    return lookup_legacy(interp, name, version, exact, 1, clientDataPtr);
}

const char *Tcl_PkgRequire(Tcl_Interp *interp, const char *name, const char *version, int exact) {
    return Tcl_PkgRequireEx(interp, name, version, exact, NULL);
}

int Tcl_PkgRequireProc(Tcl_Interp *interp, const char *name, Tcl_Size objc,
                       Tcl_Obj *const objv[], void *clientDataPtr) {
    char *owned_name = copy_string(name);
    Tcl_Preserve(interp);
    const char *result = lookup_package(interp, owned_name, objc, objv, 1, clientDataPtr);
    if (result) Xtl_SetResultStr(interp, result);
    Tcl_Release(interp);
    Tcl_Free(owned_name);
    return result ? TCL_OK : TCL_ERROR;
}

static int package_ifneeded(Tcl_Interp *interp, struct Xtl_TclPackages *state,
                            int objc, Tcl_Obj *const *objv) {
    if (objc != 4 && objc != 5) {
        Tcl_WrongNumArgs(interp, 2, objv, "package version ?script?");
        return TCL_ERROR;
    }
    const char *name = Tcl_GetString(objv[2]);
    const char *version_string = Tcl_GetString(objv[3]);
    Version version;
    if (get_version(interp, version_string, &version) != TCL_OK) return TCL_ERROR;
    struct Package *package = find_package(state, name, objc == 5);
    struct AvailablePackage **slot = package ? &package->available : NULL;
    if (slot) {
        for (; *slot; slot = &(*slot)->next) {
            Version existing;
            read_version((*slot)->version, strlen((*slot)->version), &existing);
            if (compare_versions(version, 0, existing, 0) == 0) break;
        }
    }
    if (objc == 4) {
        if (slot && *slot) Tcl_SetObjResult(interp, (*slot)->script);
        return TCL_OK;
    }
    Tcl_IncrRefCount(objv[4]);
    if (*slot) {
        Tcl_DecrRefCount((*slot)->script);
    } else {
        *slot = Tcl_Alloc(sizeof(**slot));
        **slot = (struct AvailablePackage){.version = copy_string(version_string)};
    }
    (*slot)->script = objv[4];
    return TCL_OK;
}

static int package_lookup_command(Tcl_Interp *interp, int objc, Tcl_Obj *const *objv, int load) {
    int exact = objc >= 3 && strcmp(Tcl_GetString(objv[2]), "-exact") == 0;
    if (objc < 3 || (exact && objc != 5)) {
        Tcl_WrongNumArgs(interp, 2, objv, "?-exact? package ?requirement ...?");
        return TCL_ERROR;
    }
    const char *name = Tcl_GetString(objv[2 + exact]);
    Tcl_Obj *requirement = NULL;
    Tcl_Obj *const *requirements = objv + 3;
    Tcl_Size count = objc - 3;
    if (exact) {
        if (legacy_requirement(interp, Tcl_GetString(objv[4]), 1, &requirement) != TCL_OK)
            return TCL_ERROR;
        count = 1;
        requirements = &requirement;
    }
    const char *result = lookup_package(interp, name, count, requirements, load, NULL);
    if (requirement) Tcl_DecrRefCount(requirement);
    if (!result) return TCL_ERROR;
    Xtl_SetResultStr(interp, result);
    return TCL_OK;
}

static int package_versions(Tcl_Interp *interp, struct Package *package) {
    Tcl_DString result;
    Tcl_DStringInit(&result);
    if (package) {
        for (struct AvailablePackage *p = package->available; p; p = p->next)
            Tcl_DStringAppendElement(&result, p->version);
    }
    Tcl_DStringResult(interp, &result);
    return TCL_OK;
}

static int package_names(Tcl_Interp *interp, struct Xtl_TclPackages *state) {
    Tcl_HashSearch search;
    Tcl_DString result;
    Tcl_DStringInit(&result);
    for (Tcl_HashEntry *entry = Tcl_FirstHashEntry(&state->table, &search); entry;
         entry = Tcl_NextHashEntry(&search)) {
        struct Package *package = Tcl_GetHashValue(entry);
        if (package->version || package->available)
            Tcl_DStringAppendElement(&result, Tcl_GetHashKey(&state->table, entry));
    }
    Tcl_DStringResult(interp, &result);
    return TCL_OK;
}

static int package_compare(Tcl_Interp *interp, int objc, Tcl_Obj *const *objv, int compare) {
    if (objc < 4 || (compare && objc != 4)) {
        Tcl_WrongNumArgs(interp, 2, objv, compare ? "version version" : "version requirement ?requirement ...?");
        return TCL_ERROR;
    }
    Version version;
    if (get_version(interp, Tcl_GetString(objv[2]), &version) != TCL_OK) return TCL_ERROR;
    int result = 0;
    if (compare) {
        Version other;
        if (get_version(interp, Tcl_GetString(objv[3]), &other) != TCL_OK) return TCL_ERROR;
        result = compare_versions(version, 0, other, 0);
    } else {
        for (int i = 3; i < objc; i++) {
            Requirement req;
            if (read_requirement(interp, Tcl_GetString(objv[i]), &req) != TCL_OK)
                return TCL_ERROR;
            if (satisfies(version, &req)) result = 1;
        }
    }
    Tcl_SetObjResult(interp, Tcl_NewIntObj(result));
    return TCL_OK;
}

static int package_command(void *data, Xtl_Interp *interp, int objc, Tcl_Obj *const *objv) {
    (void)data;
    static const char *const options[] = {
        "forget", "ifneeded", "names", "prefer", "present", "provide", "require",
        "unknown", "vcompare", "versions", "vsatisfies", NULL
    };
    enum {FORGET, IFNEEDED, NAMES, PREFER, PRESENT, PROVIDE, REQUIRE,
          UNKNOWN, VCOMPARE, VERSIONS, VSATISFIES};
    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "option ?arg ...?");
        return TCL_ERROR;
    }
    int option;
    if (Tcl_GetIndexFromObj(interp, objv[1], options, "option", 0, &option) != TCL_OK)
        return TCL_ERROR;
    struct Xtl_TclPackages *state = packages(interp);
    const char *name = objc >= 3 ? Tcl_GetString(objv[2]) : NULL;
    const char *usage;
    switch (option) {
    case FORGET:
        for (int i = 2; i < objc; i++) {
            Tcl_HashEntry *entry = Tcl_FindHashEntry(&state->table, Tcl_GetString(objv[i]));
            if (!entry) continue;
            free_package(Tcl_GetHashValue(entry));
            Tcl_DeleteHashEntry(entry);
        }
        return TCL_OK;
    case IFNEEDED:
        return package_ifneeded(interp, state, objc, objv);
    case NAMES:
        if (objc == 2) return package_names(interp, state);
        usage = "";
        break;
    case PREFER:
        if (objc > 3) {
            usage = "?latest|stable?";
            break;
        }
        if (objc == 3 && strcmp(name, "latest") == 0) {
            state->prefer_latest = 1;
        } else if (objc == 3 && strcmp(name, "stable") != 0) {
            return Xtl_SetError(interp, "bad preference \"%s\": must be latest or stable", name);
        }
        Xtl_SetResultStr(interp, state->prefer_latest ? "latest" : "stable");
        return TCL_OK;
    case PRESENT:
    case REQUIRE:
        return package_lookup_command(interp, objc, objv, option == REQUIRE);
    case PROVIDE:
        if (objc == 4) {
            Version version;
            const char *text = Tcl_GetString(objv[3]);
            if (get_version(interp, text, &version) != TCL_OK) return TCL_ERROR;
            return Tcl_PkgProvide(interp, name, text);
        }
        if (objc == 3) {
            struct Package *package = find_package(state, name, 0);
            Xtl_SetResultStr(interp, package && package->version ? package->version : "");
            return TCL_OK;
        }
        usage = "package ?version?";
        break;
    case UNKNOWN:
        if (objc == 2) {
            if (state->unknown) Tcl_SetObjResult(interp, state->unknown);
            return TCL_OK;
        }
        if (objc == 3) {
            if (*name) Tcl_IncrRefCount(objv[2]);
            if (state->unknown) Tcl_DecrRefCount(state->unknown);
            state->unknown = *name ? objv[2] : NULL;
            return TCL_OK;
        }
        usage = "?command?";
        break;
    case VERSIONS:
        if (objc == 3) return package_versions(interp, find_package(state, name, 0));
        usage = "package";
        break;
    default:
        return package_compare(interp, objc, objv, option == VCOMPARE);
    }
    Tcl_WrongNumArgs(interp, 2, objv, usage);
    return TCL_ERROR;
}

void Xtl_TclPackageInit(Xtl_Interp *interp) {
    Xtl_CreateObjCommand(interp, "package", package_command, NULL, NULL);
    Tcl_PkgProvide(interp, "Tcl", TCL_PATCH_LEVEL);
}
