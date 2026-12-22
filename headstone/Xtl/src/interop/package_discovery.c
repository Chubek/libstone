#include "internal.h"
#include "tcl.h"

#ifndef _WIN32
#include <dirent.h>
#include <unistd.h>
#else
extern FILE *Xtl_WindowsOpenUtf8(const char *, const wchar_t *);
extern void Xtl_WindowsScanPackageDirs(Xtl_Interp *,const char *,void (*)(Xtl_Interp *,const char *));
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Indexes are evaluated in a procedure frame, as in Tcl: $dir is local,
 * while explicit global declarations in the index still work. */
static void source_index(Tcl_Interp *interp, const char *dir) {
    Tcl_DString path, command;
    Tcl_DStringInit(&path);
    Tcl_DStringAppend(&path, dir, -1);
    if (*dir) Tcl_DStringAppend(&path, "/", 1);
    Tcl_DStringAppend(&path, "pkgIndex.tcl", -1);
    Tcl_DString translated;
    Tcl_DStringInit(&translated);
#ifdef _WIN32
    FILE *probe=Xtl_WindowsOpenUtf8(Tcl_DStringValue(&path),L"rb");
    int readable=probe!=NULL;
    if(probe)fclose(probe);
#else
    const char *filename = Tcl_TranslateFileName(NULL, Tcl_DStringValue(&path), &translated);
    int readable=filename && access(filename,R_OK)==0;
#endif
    if (readable) {
        Tcl_DStringInit(&command);
        Tcl_DStringAppend(&command, "::xtl_pkg_source", -1);
        Tcl_DStringAppendElement(&command, dir);
        if (Tcl_EvalEx(interp, Tcl_DStringValue(&command),
                       Tcl_DStringLength(&command), TCL_EVAL_GLOBAL) != TCL_OK) {
            fprintf(stderr, "error reading package index file %s: %s\n",
                    Tcl_DStringValue(&path), Tcl_GetStringResult(interp));
        }
        Tcl_DStringFree(&command);
    }
    Tcl_DStringFree(&translated);
    Tcl_DStringFree(&path);
}

static void scan_dir(Tcl_Interp *interp, const char *dir) {
#ifdef _WIN32
    Xtl_WindowsScanPackageDirs(interp,dir,source_index);
#else
    Tcl_DString translated;
    Tcl_DStringInit(&translated);
    const char *path = Tcl_TranslateFileName(NULL, *dir ? dir : ".", &translated);
    DIR *stream = path ? opendir(path) : NULL;
    if (stream) {
        struct dirent *entry;
        while ((entry = readdir(stream)) != NULL) {
            if (entry->d_name[0] == '.') continue;
            Tcl_DString child;
            Tcl_DStringInit(&child);
            Tcl_DStringAppend(&child, dir, -1);
            if (*dir) Tcl_DStringAppend(&child, "/", 1);
            Tcl_DStringAppend(&child, entry->d_name, -1);
            source_index(interp, Tcl_DStringValue(&child));
            Tcl_DStringFree(&child);
        }
        closedir(stream);
    }
    Tcl_DStringFree(&translated);
#endif
    source_index(interp, dir);
}

static int discover(void *clientData, Xtl_Interp *interp, int objc,
                    Xtl_Obj *const objv[]) {
    (void)clientData;
    (void)objc;
    (void)objv;
    Tcl_HashTable seen;
    Tcl_InitHashTable(&seen, TCL_STRING_KEYS);
    int code = TCL_OK;
    for (;;) {
        Tcl_Obj *path = Tcl_GetVar2Ex(interp, "auto_path", NULL, TCL_GLOBAL_ONLY);
        if (!path) break;
        Tcl_IncrRefCount(path);
        Tcl_Size count;
        Tcl_Obj **dirs;
        if (Tcl_ListObjGetElements(interp, path, &count, &dirs) != TCL_OK) {
            Tcl_DecrRefCount(path);
            code = TCL_ERROR;
            break;
        }
        int found = 0;
        for (Tcl_Size i = count; i > 0; --i) {
            const char *dir = Tcl_GetString(dirs[i - 1]);
            int fresh;
            Tcl_CreateHashEntry(&seen, dir, &fresh);
            if (!fresh) continue;
            found = 1;
            scan_dir(interp, dir);
        }
        Tcl_DecrRefCount(path);
        if (!found) break;
    }
    Tcl_DeleteHashTable(&seen);
    if (code == TCL_OK) Tcl_ResetResult(interp);
    return code;
}

void Xtl_PackageDiscoveryInit(Xtl_Interp *interp) {
    const char *path = getenv("TCLLIBPATH");
    Tcl_Obj *value = Tcl_NewStringObj(path ? path : "", -1);
    Tcl_IncrRefCount(value);
    Tcl_Obj *paths = Tcl_DuplicateObj(value);
    Tcl_DecrRefCount(value);
    if (paths) {
        Tcl_IncrRefCount(paths);
        const char *library = getenv("XTL_LIBRARY");
#ifdef XTL_DEFAULT_LIBRARY
        if (!library || !*library) library = XTL_DEFAULT_LIBRARY;
#endif
        if (library && *library) {
            Tcl_Obj *dir = Tcl_NewStringObj(library, -1);
            if (dir) {
                Tcl_ListObjAppendElement(NULL, paths, dir);
                Tcl_BounceRefCount(dir);
            }
        }
        Tcl_SetVar2Ex(interp, "auto_path", NULL, paths, TCL_GLOBAL_ONLY);
        Tcl_DecrRefCount(paths);
    }
    Xtl_CreateObjCommand(interp, "tclPkgUnknown", discover, NULL, NULL);
    Tcl_Eval(interp,
        "proc ::xtl_pkg_source {dir} {source [file join $dir pkgIndex.tcl]};"
        "package unknown tclPkgUnknown");
    Tcl_ResetResult(interp);
}
