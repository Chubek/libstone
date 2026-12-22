#include "../../runtime/scope.h"
#include <stdint.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <string.h>
#endif

static char *platform_strdup_result(Xtl_Interp *ip, const char *text) {
    char *copy = dt_strdup(text ? text : "");
    if (!copy && ip) Xtl_SetError(ip, "out of memory");
    return copy;
}

#if defined(_WIN32)
static wchar_t *utf8_to_wide(Xtl_Interp *ip, const char *text) {
    int needed;
    wchar_t *wide;
    if (!text) {
        if (ip) Xtl_SetError(ip, "empty path");
        return NULL;
    }
    needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1,
                                 NULL, 0);
    if (needed <= 0) {
        if (ip) Xtl_SetError(ip, "invalid UTF-8 path");
        return NULL;
    }
    wide = (wchar_t *)dt_malloc((size_t)needed * sizeof(*wide));
    if (!wide) {
        if (ip) Xtl_SetError(ip, "out of memory");
        return NULL;
    }
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, needed);
    return wide;
}

static char *wide_to_utf8(Xtl_Interp *ip, const wchar_t *wide) {
    int needed;
    char *text;
    needed = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (needed <= 0) {
        if (ip) Xtl_SetError(ip, "path conversion failed");
        return NULL;
    }
    text = (char *)dt_malloc((size_t)needed);
    if (!text) {
        if (ip) Xtl_SetError(ip, "out of memory");
        return NULL;
    }
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, needed, NULL, NULL);
    return text;
}
#endif

int Xtl_PlatformPathExists(const char *path) {
#if defined(_WIN32)
    DWORD attrs;
    wchar_t *wide = utf8_to_wide(NULL, path);
    if (!wide) return 0;
    attrs = GetFileAttributesW(wide);
    dt_free(wide);
    return attrs != INVALID_FILE_ATTRIBUTES;
#else
    return path && path[0] != '\0';
#endif
}

int Xtl_PlatformPathIsDirectory(const char *path) {
#if defined(_WIN32)
    DWORD attrs;
    wchar_t *wide = utf8_to_wide(NULL, path);
    if (!wide) return 0;
    attrs = GetFileAttributesW(wide);
    dt_free(wide);
    return attrs != INVALID_FILE_ATTRIBUTES &&
           (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    (void)path;
    return 0;
#endif
}

int Xtl_PlatformPathIsAbsolute(const char *path) {
    if (!path || path[0] == '\0') return 0;
    if ((path[0] == '\\') || (path[0] == '/')) return 1;
    return ((path[0] >= 'A' && path[0] <= 'Z') ||
            (path[0] >= 'a' && path[0] <= 'z')) &&
           path[1] == ':' && (path[2] == '\\' || path[2] == '/');
}

char *Xtl_PlatformNormalizePath(Xtl_Interp *ip, const char *path) {
#if defined(_WIN32)
    DWORD needed;
    wchar_t *wide;
    wchar_t *full;
    char *result;
    if (!path || path[0] == '\0') {
        if (ip) Xtl_SetError(ip, "empty path");
        return NULL;
    }
    wide = utf8_to_wide(ip, path);
    if (!wide) return NULL;
    needed = GetFullPathNameW(wide, 0, NULL, NULL);
    if (needed == 0) {
        dt_free(wide);
        if (ip) Xtl_SetError(ip, "path normalization failed");
        return NULL;
    }
    full = (wchar_t *)dt_malloc((size_t)needed * sizeof(*full));
    if (!full) {
        dt_free(wide);
        if (ip) Xtl_SetError(ip, "out of memory");
        return NULL;
    }
    if (GetFullPathNameW(wide, needed, full, NULL) == 0) {
        dt_free(full);
        dt_free(wide);
        if (ip) Xtl_SetError(ip, "path normalization failed");
        return NULL;
    }
    result = wide_to_utf8(ip, full);
    dt_free(full);
    dt_free(wide);
    return result;
#else
    return platform_strdup_result(ip, path);
#endif
}

#ifdef _WIN32
/* Native UTF-8 filesystem command support. Keep the unsupported operations
 * explicit rather than silently pretending to provide POSIX semantics. */
FILE *Xtl_WindowsOpenUtf8(const char *path, const wchar_t *mode) {
    wchar_t *wide=utf8_to_wide(NULL,path);
    if(!wide) return NULL;
    FILE *f=_wfopen(wide,mode);dt_free(wide);return f;
}
static void slashes(char *p) { for(;*p;p++)if(*p=='\\')*p='/'; }
static int win_result(Xtl_Interp *ip,char *value) {
    if(!value)return Xtl_SetError(ip,"filesystem path conversion failed");
    slashes(value);Xtl_SetResultStr(ip,value);dt_free(value);return XTL_OK;
}
static int win_pwd(void *data,Xtl_Interp *ip,int n,Xtl_Obj *const *v) {
    (void)data;(void)v;
    if(n!=1)return Xtl_WrongArgs(ip,"pwd");
    return win_result(ip,Xtl_PlatformNormalizePath(ip,"."));
}
static int win_cd(void *data,Xtl_Interp *ip,int n,Xtl_Obj *const *v) {
    (void)data;
    if(n!=2)return Xtl_WrongArgs(ip,"cd directory");
    const char *path=Xtl_GetString(v[1]);
    wchar_t *w=utf8_to_wide(ip,path);if(!w)return XTL_ERROR;
    BOOL ok=SetCurrentDirectoryW(w);dt_free(w);
    if(!ok)return Xtl_SetError(ip,"cannot change directory: %s",path);
    Xtl_ResetResult(ip);return XTL_OK;
}
static int win_join(Xtl_Interp *ip,int n,Xtl_Obj *const *v) {
    Tcl_DString path;Tcl_DStringInit(&path);
    for(int i=2;i<n;i++) {
        const char *s=Xtl_GetString(v[i]);if(!*s)continue;
        if(Xtl_PlatformPathIsAbsolute(s) || (s[0]&&s[1]==':'))Tcl_DStringSetLength(&path,0);
        const char *current=Tcl_DStringValue(&path);size_t len=strlen(current);
        if(len && current[len-1]!='/' && current[len-1]!='\\' && current[len-1]!=':')Tcl_DStringAppend(&path,"/",1);
        Tcl_DStringAppend(&path,s,-1);
    }
    char *result=dt_strdup(Tcl_DStringValue(&path));Tcl_DStringFree(&path);
    return win_result(ip,result);
}
static int win_file(void *data,Xtl_Interp *ip,int n,Xtl_Obj *const *v) {
    (void)data;
    if(n<3)return Xtl_WrongArgs(ip,"file subcommand name ?arg ...?");
    const char *op=Xtl_GetString(v[1]),*path=Xtl_GetString(v[2]);
    if(!strcmp(op,"join"))return win_join(ip,n,v);
    if(n!=3)return Xtl_WrongArgs(ip,"file subcommand name");
    if(!strcmp(op,"exists"))return Xtl_IntResult(ip,Xtl_PlatformPathExists(path));
    if(!strcmp(op,"isdirectory"))return Xtl_IntResult(ip,Xtl_PlatformPathIsDirectory(path));
    if(!strcmp(op,"isfile"))return Xtl_IntResult(ip,Xtl_PlatformPathExists(path)&&!Xtl_PlatformPathIsDirectory(path));
    if(!strcmp(op,"normalize"))return win_result(ip,Xtl_PlatformNormalizePath(ip,path));
    if(!strcmp(op,"pathtype")) {
        const char *kind=Xtl_PlatformPathIsAbsolute(path)?"absolute":"relative";
        if((path[0]=='/' || path[0]=='\\') && path[1]!='/' && path[1]!='\\')kind="volumerelative";
        else if(path[0]&&path[1]==':'&&!Xtl_PlatformPathIsAbsolute(path))kind="volumerelative";
        Xtl_SetResultStr(ip,kind);return XTL_OK;
    }
    if(!strcmp(op,"dirname") || !strcmp(op,"tail")) {
        char *s=dt_strdup(path);if(!s)return Xtl_SetError(ip,"out of memory");
        slashes(s);size_t len=strlen(s);while(len>1 && s[len-1]=='/' && !(len==3&&s[1]==':'))s[--len]=0;
        char *last=strrchr(s,'/');
        if(!strcmp(op,"tail")) {
            Xtl_SetResultStr(ip,last?last+1:(len>=2&&s[1]==':'?s+2:s));
        } else {
            if(last) {
                if(last==s || (last==s+2&&s[1]==':'))last[1]=0;else *last=0;
                Xtl_SetResultStr(ip,s);
            } else if(len>=2&&s[1]==':') {s[2]=0;Xtl_SetResultStr(ip,s);}
            else Xtl_SetResultStr(ip,".");
        }
        dt_free(s);return XTL_OK;
    }
    if(!strcmp(op,"size") || !strcmp(op,"mtime")) {
        wchar_t *w=utf8_to_wide(ip,path);if(!w)return XTL_ERROR;
        WIN32_FILE_ATTRIBUTE_DATA attrs;
        BOOL ok=GetFileAttributesExW(w,GetFileExInfoStandard,&attrs);dt_free(w);
        if(!ok)return Xtl_SetError(ip,"cannot stat file: %s",path);
        Tcl_Obj *result;
        if(!strcmp(op,"size")) {
            uint64_t size=((uint64_t)attrs.nFileSizeHigh<<32)|attrs.nFileSizeLow;
            result=Tcl_NewWideUIntObj(size);
        } else {
            uint64_t ticks=((uint64_t)attrs.ftLastWriteTime.dwHighDateTime<<32)|attrs.ftLastWriteTime.dwLowDateTime;
            result=Tcl_NewWideIntObj((Tcl_WideInt)(ticks/10000000ULL)-11644473600LL);
        }
        if(!result)return Xtl_SetError(ip,"out of memory");
        Tcl_SetObjResult(ip,result);return XTL_OK;
    }
    return Xtl_SetError(ip,"file subcommand '%s' is not implemented on native Windows",op);
}
void Xtl_WindowsScanPackageDirs(Xtl_Interp *ip,const char *dir,void (*visit)(Xtl_Interp *,const char *)) {
    Tcl_DString glob;Tcl_DStringInit(&glob);
    Tcl_DStringAppend(&glob,*dir?dir:".",-1);Tcl_DStringAppend(&glob,"/*",2);
    wchar_t *pattern=utf8_to_wide(ip,Tcl_DStringValue(&glob));Tcl_DStringFree(&glob);
    if(!pattern)return;
    WIN32_FIND_DATAW entry;
    HANDLE h=FindFirstFileW(pattern,&entry);dt_free(pattern);
    if(h==INVALID_HANDLE_VALUE)return;
    do {
        if(entry.cFileName[0]==L'.' || !(entry.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))continue;
        char *name=wide_to_utf8(ip,entry.cFileName);if(!name)continue;
        Tcl_DString child;Tcl_DStringInit(&child);Tcl_DStringAppend(&child,dir,-1);
        if(*dir)Tcl_DStringAppend(&child,"/",1);
        Tcl_DStringAppend(&child,name,-1);dt_free(name);
        visit(ip,Tcl_DStringValue(&child));Tcl_DStringFree(&child);
    } while(FindNextFileW(h,&entry));
    FindClose(h);
}
int Xtl_WindowsFilesystemInit(Xtl_Interp *ip) {
    if(Xtl_CreateObjCommand(ip,"file",win_file,NULL,NULL)!=XTL_OK)return XTL_ERROR;
    if(Xtl_CreateObjCommand(ip,"pwd",win_pwd,NULL,NULL)!=XTL_OK)return XTL_ERROR;
    return Xtl_CreateObjCommand(ip,"cd",win_cd,NULL,NULL);
}
#endif
