#include "../../runtime/internal.h"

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
