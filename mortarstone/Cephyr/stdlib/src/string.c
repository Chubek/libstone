#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

void *memcpy(void *restrict dest, const void *restrict src, size_t count)
{
    unsigned char *d = (unsigned char *)dest;
    const unsigned char *s = (const unsigned char *)src;

    while (count != 0) {
        *d++ = *s++;
        --count;
    }
    return dest;
}

void *memmove(void *dest, const void *src, size_t count)
{
    unsigned char *d = (unsigned char *)dest;
    const unsigned char *s = (const unsigned char *)src;

    if (d == s || count == 0)
        return dest;
    if ((uintptr_t)d < (uintptr_t)s) {
        while (count != 0) {
            *d++ = *s++;
            --count;
        }
    } else {
        d += count;
        s += count;
        while (count != 0) {
            *--d = *--s;
            --count;
        }
    }
    return dest;
}

void *memset(void *dest, int value, size_t count)
{
    unsigned char *d = (unsigned char *)dest;

    while (count != 0) {
        *d++ = (unsigned char)value;
        --count;
    }
    return dest;
}

int memcmp(const void *lhs, const void *rhs, size_t count)
{
    const unsigned char *a = (const unsigned char *)lhs;
    const unsigned char *b = (const unsigned char *)rhs;

    while (count != 0) {
        if (*a != *b)
            return *a < *b ? -1 : 1;
        ++a;
        ++b;
        --count;
    }
    return 0;
}

void *memchr(const void *ptr, int value, size_t count)
{
    const unsigned char *p = (const unsigned char *)ptr;
    unsigned char byte = (unsigned char)value;

    while (count != 0) {
        if (*p == byte)
            return (void *)p;
        ++p;
        --count;
    }
    return NULL;
}

size_t strlen(const char *str)
{
    const char *end = str;
    while (*end != '\0')
        ++end;
    return (size_t)(end - str);
}

size_t strnlen(const char *str, size_t max_count)
{
    size_t length = 0;
    while (length < max_count && str[length] != '\0')
        ++length;
    return length;
}

char *strcpy(char *restrict dest, const char *restrict src)
{
    char *result = dest;
    do {
        *dest++ = *src;
    } while (*src++ != '\0');
    return result;
}

char *strncpy(char *restrict dest, const char *restrict src, size_t count)
{
    char *result = dest;

    while (count != 0 && *src != '\0') {
        *dest++ = *src++;
        --count;
    }
    while (count != 0) {
        *dest++ = '\0';
        --count;
    }
    return result;
}

char *strcat(char *restrict dest, const char *restrict src)
{
    char *result = dest;
    while (*dest != '\0')
        ++dest;
    do {
        *dest++ = *src;
    } while (*src++ != '\0');
    return result;
}

char *strncat(char *restrict dest, const char *restrict src, size_t count)
{
    char *result = dest;
    while (*dest != '\0')
        ++dest;
    while (count != 0 && *src != '\0') {
        *dest++ = *src++;
        --count;
    }
    *dest = '\0';
    return result;
}

int strcmp(const char *lhs, const char *rhs)
{
    const unsigned char *a = (const unsigned char *)lhs;
    const unsigned char *b = (const unsigned char *)rhs;

    while (*a != '\0' && *a == *b) {
        ++a;
        ++b;
    }
    if (*a == *b)
        return 0;
    return *a < *b ? -1 : 1;
}

int strncmp(const char *lhs, const char *rhs, size_t count)
{
    const unsigned char *a = (const unsigned char *)lhs;
    const unsigned char *b = (const unsigned char *)rhs;

    while (count != 0) {
        if (*a != *b)
            return *a < *b ? -1 : 1;
        if (*a == '\0')
            return 0;
        ++a;
        ++b;
        --count;
    }
    return 0;
}

int strcoll(const char *lhs, const char *rhs)
{
    return strcmp(lhs, rhs);
}

size_t strxfrm(char *restrict dest, const char *restrict src, size_t count)
{
    size_t length = strlen(src);
    if (length < count)
        memcpy(dest, src, length + 1);
    return length;
}

char *strchr(const char *str, int ch)
{
    char target = (char)ch;
    for (;;) {
        if (*str == target)
            return (char *)str;
        if (*str == '\0')
            return NULL;
        ++str;
    }
}

char *strrchr(const char *str, int ch)
{
    const char *last = NULL;
    char target = (char)ch;

    do {
        if (*str == target)
            last = str;
    } while (*str++ != '\0');
    return (char *)last;
}

static int char_in_set(unsigned char ch, const char *set)
{
    while (*set != '\0') {
        if (ch == (unsigned char)*set++)
            return 1;
    }
    return 0;
}

size_t strspn(const char *str, const char *accept)
{
    size_t count = 0;
    while (str[count] != '\0' &&
           char_in_set((unsigned char)str[count], accept))
        ++count;
    return count;
}

size_t strcspn(const char *str, const char *reject)
{
    size_t count = 0;
    while (str[count] != '\0' &&
           !char_in_set((unsigned char)str[count], reject))
        ++count;
    return count;
}

char *strpbrk(const char *str, const char *breakset)
{
    while (*str != '\0') {
        if (char_in_set((unsigned char)*str, breakset))
            return (char *)str;
        ++str;
    }
    return NULL;
}

char *strstr(const char *haystack, const char *needle)
{
    size_t needle_length;

    if (*needle == '\0')
        return (char *)haystack;
    needle_length = strlen(needle);
    while (*haystack != '\0') {
        if (*haystack == *needle &&
            strncmp(haystack, needle, needle_length) == 0)
            return (char *)haystack;
        ++haystack;
    }
    return NULL;
}

char *strtok(char *restrict str, const char *restrict delimiters)
{
    static char *next;
    char *token;

    if (str != NULL)
        next = str;
    if (next == NULL)
        return NULL;

    next += strspn(next, delimiters);
    if (*next == '\0') {
        next = NULL;
        return NULL;
    }

    token = next;
    next += strcspn(next, delimiters);
    if (*next != '\0')
        *next++ = '\0';
    else
        next = NULL;
    return token;
}

/* One message per value that <errno.h> defines, so every errno the library can
   report has a description.  Aliases (EWOULDBLOCK, EDEADLOCK, ENOTSUP) share
   the value of their canonical name and therefore need no separate entry. */
static const char *const error_messages[EHWPOISON + 1] = {
    [0] = "No error",
    [EPERM] = "Operation not permitted",
    [ENOENT] = "No such file or directory",
    [ESRCH] = "No such process",
    [EINTR] = "Interrupted system call",
    [EIO] = "Input/output error",
    [ENXIO] = "No such device or address",
    [E2BIG] = "Argument list too long",
    [ENOEXEC] = "Exec format error",
    [EBADF] = "Bad file descriptor",
    [ECHILD] = "No child processes",
    [EAGAIN] = "Resource temporarily unavailable",
    [ENOMEM] = "Cannot allocate memory",
    [EACCES] = "Permission denied",
    [EFAULT] = "Bad address",
    [ENOTBLK] = "Block device required",
    [EBUSY] = "Device or resource busy",
    [EEXIST] = "File exists",
    [EXDEV] = "Invalid cross-device link",
    [ENODEV] = "No such device",
    [ENOTDIR] = "Not a directory",
    [EISDIR] = "Is a directory",
    [EINVAL] = "Invalid argument",
    [ENFILE] = "Too many open files in system",
    [EMFILE] = "Too many open files",
    [ENOTTY] = "Inappropriate ioctl for device",
    [ETXTBSY] = "Text file busy",
    [EFBIG] = "File too large",
    [ENOSPC] = "No space left on device",
    [ESPIPE] = "Illegal seek",
    [EROFS] = "Read-only file system",
    [EMLINK] = "Too many links",
    [EPIPE] = "Broken pipe",
    [EDOM] = "Numerical argument out of domain",
    [ERANGE] = "Numerical result out of range",
    [EDEADLK] = "Resource deadlock avoided",
    [ENAMETOOLONG] = "File name too long",
    [ENOLCK] = "No locks available",
    [ENOSYS] = "Function not implemented",
    [ENOTEMPTY] = "Directory not empty",
    [ELOOP] = "Too many levels of symbolic links",
    [ENOMSG] = "No message of desired type",
    [EIDRM] = "Identifier removed",
    [ECHRNG] = "Channel number out of range",
    [EL2NSYNC] = "Level 2 not synchronized",
    [EL3HLT] = "Level 3 halted",
    [EL3RST] = "Level 3 reset",
    [ELNRNG] = "Link number out of range",
    [EUNATCH] = "Protocol driver not attached",
    [ENOCSI] = "No CSI structure available",
    [EL2HLT] = "Level 2 halted",
    [EBADE] = "Invalid exchange",
    [EBADR] = "Invalid request descriptor",
    [EXFULL] = "Exchange full",
    [ENOANO] = "No anode",
    [EBADRQC] = "Invalid request code",
    [EBADSLT] = "Invalid slot",
    [EBFONT] = "Bad font file format",
    [ENOSTR] = "Device not a stream",
    [ENODATA] = "No data available",
    [ETIME] = "Timer expired",
    [ENOSR] = "Out of streams resources",
    [ENONET] = "Machine is not on the network",
    [ENOPKG] = "Package not installed",
    [EREMOTE] = "Object is remote",
    [ENOLINK] = "Link has been severed",
    [EADV] = "Advertise error",
    [ESRMNT] = "Srmount error",
    [ECOMM] = "Communication error on send",
    [EPROTO] = "Protocol error",
    [EMULTIHOP] = "Multihop attempted",
    [EDOTDOT] = "RFS specific error",
    [EBADMSG] = "Bad message",
    [EOVERFLOW] = "Value too large for defined data type",
    [ENOTUNIQ] = "Name not unique on network",
    [EBADFD] = "File descriptor in bad state",
    [EREMCHG] = "Remote address changed",
    [ELIBACC] = "Cannot access a needed shared library",
    [ELIBBAD] = "Accessing a corrupted shared library",
    [ELIBSCN] = ".lib section in a.out corrupted",
    [ELIBMAX] = "Attempting to link in too many shared libraries",
    [ELIBEXEC] = "Cannot exec a shared library directly",
    [EILSEQ] = "Invalid or incomplete multibyte or wide character",
    [ERESTART] = "Interrupted system call should be restarted",
    [ESTRPIPE] = "Streams pipe error",
    [EUSERS] = "Too many users",
    [ENOTSOCK] = "Socket operation on non-socket",
    [EDESTADDRREQ] = "Destination address required",
    [EMSGSIZE] = "Message too long",
    [EPROTOTYPE] = "Protocol wrong type for socket",
    [ENOPROTOOPT] = "Protocol not available",
    [EPROTONOSUPPORT] = "Protocol not supported",
    [ESOCKTNOSUPPORT] = "Socket type not supported",
    [EOPNOTSUPP] = "Operation not supported",
    [EPFNOSUPPORT] = "Protocol family not supported",
    [EAFNOSUPPORT] = "Address family not supported by protocol",
    [EADDRINUSE] = "Address already in use",
    [EADDRNOTAVAIL] = "Cannot assign requested address",
    [ENETDOWN] = "Network is down",
    [ENETUNREACH] = "Network is unreachable",
    [ENETRESET] = "Network dropped connection on reset",
    [ECONNABORTED] = "Software caused connection abort",
    [ECONNRESET] = "Connection reset by peer",
    [ENOBUFS] = "No buffer space available",
    [EISCONN] = "Transport endpoint is already connected",
    [ENOTCONN] = "Transport endpoint is not connected",
    [ESHUTDOWN] = "Cannot send after transport endpoint shutdown",
    [ETOOMANYREFS] = "Too many references: cannot splice",
    [ETIMEDOUT] = "Connection timed out",
    [ECONNREFUSED] = "Connection refused",
    [EHOSTDOWN] = "Host is down",
    [EHOSTUNREACH] = "No route to host",
    [EALREADY] = "Operation already in progress",
    [EINPROGRESS] = "Operation now in progress",
    [ESTALE] = "Stale file handle",
    [EUCLEAN] = "Structure needs cleaning",
    [ENOTNAM] = "Not a XENIX named type file",
    [ENAVAIL] = "No XENIX semaphores available",
    [EISNAM] = "Is a named type file",
    [EREMOTEIO] = "Remote I/O error",
    [EDQUOT] = "Disk quota exceeded",
    [ENOMEDIUM] = "No medium found",
    [EMEDIUMTYPE] = "Wrong medium type",
    [ECANCELED] = "Operation canceled",
    [ENOKEY] = "Required key not available",
    [EKEYEXPIRED] = "Key has expired",
    [EKEYREVOKED] = "Key has been revoked",
    [EKEYREJECTED] = "Key was rejected by service",
    [EOWNERDEAD] = "Owner died",
    [ENOTRECOVERABLE] = "State not recoverable",
    [ERFKILL] = "Operation not possible due to RF-kill",
    [EHWPOISON] = "Memory page has hardware error",
};

char *strerror(int errnum)
{
    if (errnum >= 0 && errnum <= EHWPOISON &&
        error_messages[errnum] != NULL)
        return (char *)error_messages[errnum];
    return (char *)"Unknown error";
}

wchar_t *wcscpy(wchar_t *restrict dest, const wchar_t *restrict src)
{
    wchar_t *result = dest;
    do {
        *dest++ = *src;
    } while (*src++ != 0);
    return result;
}

wchar_t *wcsncpy(wchar_t *restrict dest, const wchar_t *restrict src, size_t n)
{
    size_t i = 0;
    while (i < n && src[i] != 0) {
        dest[i] = src[i];
        ++i;
    }
    while (i < n)
        dest[i++] = 0;
    return dest;
}

wchar_t *wmemcpy(wchar_t *restrict dest, const wchar_t *restrict src, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        dest[i] = src[i];
    return dest;
}

wchar_t *wmemmove(wchar_t *dest, const wchar_t *src, size_t n)
{
    if (dest == src)
        return dest;
    if ((uintptr_t)dest < (uintptr_t)src) {
        for (size_t i = 0; i < n; ++i)
            dest[i] = src[i];
    } else {
        while (n != 0) {
            --n;
            dest[n] = src[n];
        }
    }
    return dest;
}

wchar_t *wcscat(wchar_t *restrict dest, const wchar_t *restrict src)
{
    wcscpy(dest + wcslen(dest), src);
    return dest;
}

wchar_t *wcsncat(wchar_t *restrict dest, const wchar_t *restrict src, size_t n)
{
    wchar_t *end = dest + wcslen(dest);
    while (n != 0 && *src != 0) {
        *end++ = *src++;
        --n;
    }
    *end = 0;
    return dest;
}

static int wide_compare(wchar_t a, wchar_t b)
{
    return (a > b) - (a < b);
}

int wcscmp(const wchar_t *a, const wchar_t *b)
{
    while (*a != 0 && *a == *b) {
        ++a;
        ++b;
    }
    return wide_compare(*a, *b);
}

int wcscoll(const wchar_t *a, const wchar_t *b)
{
    return wcscmp(a, b);
}

int wcsncmp(const wchar_t *a, const wchar_t *b, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        if (a[i] != b[i])
            return wide_compare(a[i], b[i]);
        if (a[i] == 0)
            break;
    }
    return 0;
}

size_t wcsxfrm(wchar_t *restrict dest, const wchar_t *restrict src, size_t n)
{
    /* Numeric ordering of wide characters is the C locale's collation. */
    size_t len = wcslen(src);
    if (len < n)
        wmemcpy(dest, src, len + 1);
    return len;
}

int wmemcmp(const wchar_t *a, const wchar_t *b, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        if (a[i] != b[i])
            return wide_compare(a[i], b[i]);
    }
    return 0;
}

wchar_t *wcschr(const wchar_t *str, wchar_t wc)
{
    for (;;) {
        if (*str == wc)
            return (wchar_t *)str;
        if (*str == 0)
            return NULL;
        ++str;
    }
}

size_t wcscspn(const wchar_t *str, const wchar_t *reject)
{
    size_t n = 0;
    while (str[n] != 0 && wcschr(reject, str[n]) == NULL)
        ++n;
    return n;
}

wchar_t *wcspbrk(const wchar_t *str, const wchar_t *accept)
{
    size_t n = wcscspn(str, accept);
    return str[n] == 0 ? NULL : (wchar_t *)str + n;
}

wchar_t *wcsrchr(const wchar_t *str, wchar_t wc)
{
    const wchar_t *last = NULL;
    do {
        if (*str == wc)
            last = str;
    } while (*str++ != 0);
    return (wchar_t *)last;
}

size_t wcsspn(const wchar_t *str, const wchar_t *accept)
{
    size_t n = 0;
    while (str[n] != 0 && wcschr(accept, str[n]) != NULL)
        ++n;
    return n;
}

wchar_t *wcsstr(const wchar_t *str, const wchar_t *needle)
{
    size_t len = wcslen(needle);
    if (len == 0)
        return (wchar_t *)str;
    for (; *str != 0; ++str) {
        if (*str == *needle && wcsncmp(str, needle, len) == 0)
            return (wchar_t *)str;
    }
    return NULL;
}

wchar_t *wcstok(wchar_t *restrict str, const wchar_t *restrict delimiters,
                wchar_t **restrict state)
{
    if (str == NULL)
        str = *state;
    if (str != NULL) {
        str += wcsspn(str, delimiters);
        if (*str != 0) {
            wchar_t *end = str + wcscspn(str, delimiters);
            if (*end != 0) {
                *end = 0;
                *state = end + 1;
            } else {
                *state = NULL;
            }
            return str;
        }
    }
    *state = NULL;
    return NULL;
}

wchar_t *wmemchr(const wchar_t *str, wchar_t wc, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        if (str[i] == wc)
            return (wchar_t *)str + i;
    }
    return NULL;
}

size_t wcslen(const wchar_t *str)
{
    size_t n = 0;
    while (str[n] != 0)
        ++n;
    return n;
}

wchar_t *wmemset(wchar_t *dest, wchar_t wc, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        dest[i] = wc;
    return dest;
}
