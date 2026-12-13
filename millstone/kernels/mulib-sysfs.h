/**
 * @file mulib-sysfs.h
 * @brief Bounded Linux-style text attributes over native files or MuLIB VFS.
 * @details Relative paths reject traversal before I/O. Native Linux I/O
 * follows symlinks: the root and tree must be trusted, not a sandbox. No late
 * feature-test macros or third-party dependencies. Define MULIB_IMPL_SYSFS and
 * separately MULIB_IMPL_VFS. See manual/mulib-sysfs.md.
 */
#ifndef MULIB_SYSFS_H
#define MULIB_SYSFS_H
#include "mulib-vfs.h"
#ifdef __cplusplus
extern "C"
{
#endif
  typedef struct mulib_sysfs
  {
    mulib_vfs *vfs;
    char root[MULIB_VFS_PATH_CAP];
    size_t max_bytes;
  } mulib_sysfs;
  /** @brief Copy normalized absolute root and borrow vfs; NULL vfs selects
   * native Linux I/O (ENOTSUP elsewhere). max_bytes must be nonzero and <
   * SIZE_MAX.
   */
  mulib_vfs_result mulib_sysfs_init (mulib_sysfs *sys, mulib_vfs *vfs,
                                     const char *root, size_t max_bytes);
  /** @brief Validate a nonempty relative path: no empty, . or .. components,
   * leading/trailing slash, backslash, controls, or more than 4095 bytes.
   */
  mulib_vfs_result mulib_sysfs_validate (const char *relative);
  /** @brief Join the root and a validated relative path without I/O.
   * Capacity includes NUL; output is unchanged on failure. The relative path
   * may overlap output, which must be separate from the context.
   */
  mulib_vfs_result mulib_sysfs_resolve (const mulib_sysfs *sys,
                                         const char *relative, char *output,
                                         size_t capacity);
  /** @brief Get file/directory metadata; NULL or "" selects the root.
   * Native symlinks are followed. Size is advisory, especially on sysfs.
   * Output changes only on success.
   */
  mulib_vfs_result mulib_sysfs_getstat (const mulib_sysfs *sys,
                                        const char *relative,
                                        mulib_vfs_stat *info);
  /** @brief Visit immediate children; NULL or "" selects the root.
   * Names and metadata are borrowed for the callback. A nonzero callback
   * return stops with ECANCELED. Entries disappearing during native listing
   * are skipped; listing is not a snapshot.
   */
  mulib_vfs_result mulib_sysfs_list (const mulib_sysfs *sys,
                                     const char *relative,
                                     mulib_vfs_visit visit, void *user);
  /** @brief Read complete text including any newline, with NUL padding.
   * Capacity includes padding; excess data gives ELIMIT, embedded NUL gives
   * EFORMAT. On failure count is zero and output[0] is NUL when a buffer is
   * provided.
   */
  mulib_vfs_result mulib_sysfs_read (const mulib_sysfs *sys,
                                     const char *relative, char *output,
                                     size_t capacity, size_t *length);
  /** @brief Write text once at offset zero to an existing attribute; no
   * implicit newline, creation or truncation. A short write gives EIO and may
   * change data.
   */
  mulib_vfs_result mulib_sysfs_write (const mulib_sysfs *sys,
                                      const char *relative, const char *data,
                                      size_t length);
  /** @brief Read a decimal integer, allowing surrounding ASCII whitespace;
   * output changes only on success. Typed reads have a 127-byte text limit.
   */
  mulib_vfs_result mulib_sysfs_read_i64 (const mulib_sysfs *sys,
                                         const char *relative, int64_t *value);
  /** @brief Read unsigned decimal without a sign; check range exactly. */
  mulib_vfs_result mulib_sysfs_read_u64 (const mulib_sysfs *sys,
                                         const char *relative,
                                         uint64_t *value);
  /** @brief Read an unsigned hexadecimal value with an optional 0x/0X prefix
   * and surrounding ASCII whitespace (for example, a PCI vendor or device ID).
   */
  mulib_vfs_result mulib_sysfs_read_hex_u64 (const mulib_sysfs *sys,
                                              const char *relative,
                                              uint64_t *value);
  /** @brief Read exactly numeric 0 or 1 (surrounding whitespace allowed). */
  mulib_vfs_result mulib_sysfs_read_bool (const mulib_sysfs *sys,
                                          const char *relative, int *value);
  /** @brief Read unsigned decimal major:minor, each at most UINT32_MAX.
   * Only surrounding ASCII whitespace is allowed. Outputs must be distinct
   * and change only on success.
   */
  mulib_vfs_result mulib_sysfs_read_devnum (const mulib_sysfs *sys,
                                            const char *relative,
                                            uint32_t *major_id,
                                            uint32_t *minor_id);
  /** @brief Write canonical decimal followed by newline. */
  mulib_vfs_result mulib_sysfs_write_i64 (const mulib_sysfs *sys,
                                          const char *relative, int64_t value);
  /** @brief Write canonical unsigned decimal followed by newline. */
  mulib_vfs_result mulib_sysfs_write_u64 (const mulib_sysfs *sys,
                                          const char *relative,
                                          uint64_t value);
  /** @brief Write 0 or 1 followed by newline; other values are invalid. */
  mulib_vfs_result mulib_sysfs_write_bool (const mulib_sysfs *sys,
                                           const char *relative, int value);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_SYSFS) && !defined(MULIB_SYSFS_IMPLEMENTED)
#define MULIB_SYSFS_IMPLEMENTED
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#if defined(__linux__)
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __cplusplus
extern "C"
{
#endif
  mulib_vfs_result
  mulib_sysfs_validate (const char *relative)
  {
    size_t i = 0, start = 0;
    if (!relative || !relative[0])
      return MULIB_VFS_EINVAL;
    for (;;)
      {
        unsigned char c;
        if (i >= MULIB_VFS_PATH_CAP)
          return MULIB_VFS_ELIMIT;
        c = (unsigned char)relative[i];
        if (c && (c < 32 || c == 127 || c == '\\'))
          return MULIB_VFS_EINVAL;
        if (!c || c == '/')
          {
            size_t n = i - start;
            if (!n || (n == 1 && relative[start] == '.')
                || (n == 2 && relative[start] == '.'
                    && relative[start + 1] == '.'))
              return MULIB_VFS_EINVAL;
            if (!c)
              return MULIB_VFS_OK;
            start = i + 1;
          }
        ++i;
      }
  }
  mulib_vfs_result
  mulib_sysfs_init (mulib_sysfs *sys, mulib_vfs *vfs, const char *root,
                    size_t max_bytes)
  {
    char normalized[MULIB_VFS_PATH_CAP];
    mulib_vfs_result r;
    if (!sys || !max_bytes || max_bytes == SIZE_MAX
        || (vfs && !vfs->max_mounts))
      return MULIB_VFS_EINVAL;
#if !defined(__linux__)
    if (!vfs)
      return MULIB_VFS_ENOTSUP;
#endif
    r = mulib_vfs_normalize (root, normalized, sizeof (normalized));
    if (r)
      return r;
    memcpy (sys->root, normalized, strlen (normalized) + 1);
    sys->vfs = vfs;
    sys->max_bytes = max_bytes;
    return MULIB_VFS_OK;
  }
  mulib_vfs_result
  mulib_sysfs_resolve (const mulib_sysfs *sys, const char *relative,
                       char *output, size_t capacity)
  {
    const char *root_end;
    size_t root_length, relative_length, prefix_length;
    mulib_vfs_result r;
    if (!sys || !sys->max_bytes || sys->root[0] != '/' || !output || !capacity)
      return MULIB_VFS_EINVAL;
    root_end = (const char *)memchr (sys->root, 0, sizeof (sys->root));
    if (!root_end)
      return MULIB_VFS_EINVAL;
    r = mulib_sysfs_validate (relative);
    if (r)
      return r;
    root_length = (size_t)(root_end - sys->root);
    relative_length = strlen (relative);
    prefix_length = root_length + (root_length > 1);
    if (prefix_length + relative_length >= MULIB_VFS_PATH_CAP
        || prefix_length + relative_length >= capacity)
      return MULIB_VFS_ELIMIT;
    memmove (output + prefix_length, relative, relative_length + 1);
    memcpy (output, sys->root, root_length);
    if (root_length > 1)
      output[root_length] = '/';
    return MULIB_VFS_OK;
  }
  static mulib_vfs_result
  mulib_sysfs_path_ (const mulib_sysfs *sys, const char *relative, char *path)
  {
    size_t n;
    if (relative && *relative)
      return mulib_sysfs_resolve (sys, relative, path, MULIB_VFS_PATH_CAP);
    if (!sys || !sys->max_bytes || sys->root[0] != '/')
      return MULIB_VFS_EINVAL;
    for (n = 0; n < sizeof (sys->root) && sys->root[n]; ++n)
      ;
    if (n == sizeof (sys->root))
      return MULIB_VFS_EINVAL;
    memcpy (path, sys->root, n + 1);
    return MULIB_VFS_OK;
  }
#if defined(__linux__)
  static mulib_vfs_result
  mulib_sysfs_errno_ (int error)
  {
    if (error == ENOENT) return MULIB_VFS_ENOENT;
    if (error == ENOTDIR) return MULIB_VFS_ENOTDIR;
    if (error == EISDIR) return MULIB_VFS_EISDIR;
    return MULIB_VFS_EIO;
  }
  static mulib_vfs_result
  mulib_sysfs_native_stat_ (const char *path, mulib_vfs_stat *info)
  {
    struct stat st;
    int rc;
    do { rc = stat (path, &st); } while (rc < 0 && errno == EINTR);
    if (rc < 0)
      return mulib_sysfs_errno_ (errno);
    if (S_ISREG (st.st_mode))
      info->kind = MULIB_VFS_FILE;
    else if (S_ISDIR (st.st_mode))
      info->kind = MULIB_VFS_DIRECTORY;
    else
      return MULIB_VFS_ENOTSUP;
    info->size = st.st_size < 0 ? 0 : (uint64_t)st.st_size;
    return MULIB_VFS_OK;
  }
#endif
  mulib_vfs_result
  mulib_sysfs_getstat (const mulib_sysfs *sys, const char *relative,
                       mulib_vfs_stat *info)
  {
    char path[MULIB_VFS_PATH_CAP];
    mulib_vfs_stat temp;
    mulib_vfs_result r;
    if (!info)
      return MULIB_VFS_EINVAL;
    r = mulib_sysfs_path_ (sys, relative, path);
    if (r)
      return r;
    if (sys->vfs)
      r = mulib_vfs_getstat (sys->vfs, path, &temp);
    else
      {
#if defined(__linux__)
        r = mulib_sysfs_native_stat_ (path, &temp);
#else
        r = MULIB_VFS_ENOTSUP;
#endif
      }
    if (!r)
      *info = temp;
    return r;
  }
  mulib_vfs_result
  mulib_sysfs_list (const mulib_sysfs *sys, const char *relative,
                    mulib_vfs_visit visit, void *user)
  {
    char path[MULIB_VFS_PATH_CAP];
    mulib_vfs_result r;
    if (!visit)
      return MULIB_VFS_EINVAL;
    r = mulib_sysfs_path_ (sys, relative, path);
    if (r)
      return r;
    if (sys->vfs)
      return mulib_vfs_list (sys->vfs, path, visit, user);
#if defined(__linux__)
    {
      DIR *dir = opendir (path);
      size_t prefix = strlen (path);
      struct dirent *entry;
      if (!dir)
        return mulib_sysfs_errno_ (errno);
      for (;;)
        {
          size_t n, pos;
          mulib_vfs_stat info;
          errno = 0;
          entry = readdir (dir);
          if (!entry)
            {
              if (errno) r = mulib_sysfs_errno_ (errno);
              break;
            }
          if (!strcmp (entry->d_name, ".") || !strcmp (entry->d_name, ".."))
            continue;
          n = strlen (entry->d_name);
          pos = prefix + (prefix > 1);
          if (pos + n >= sizeof (path))
            { r = MULIB_VFS_ELIMIT; break; }
          if (prefix > 1) path[prefix] = '/';
          memcpy (path + pos, entry->d_name, n + 1);
          r = mulib_sysfs_native_stat_ (path, &info);
          path[prefix] = 0;
          if (r == MULIB_VFS_ENOENT)
            { r = MULIB_VFS_OK; continue; }
          if (r) break;
          if (visit (user, entry->d_name, &info))
            { r = MULIB_VFS_ECANCELED; break; }
        }
      if (closedir (dir) && !r) r = MULIB_VFS_EIO;
      return r;
    }
#else
    return MULIB_VFS_ENOTSUP;
#endif
  }
  mulib_vfs_result
  mulib_sysfs_read (const mulib_sysfs *sys, const char *relative, char *output,
                    size_t capacity, size_t *length)
  {
    char path[MULIB_VFS_PATH_CAP], extra;
    size_t limit, got = 0, more = 0;
    mulib_vfs_result r;
    if (length)
      *length = 0;
    if (!output || !capacity || !length)
      {
        if (output && capacity)
          output[0] = 0;
        return MULIB_VFS_EINVAL;
      }
    r = mulib_sysfs_resolve (sys, relative, path, sizeof (path));
    output[0] = 0;
    if (r)
      return r;
    limit = capacity - 1;
    if (limit > sys->max_bytes)
      limit = sys->max_bytes;
    if (sys->vfs)
      {
        r = mulib_vfs_read (sys->vfs, path, 0, output, limit, &got);
        if (!r && got == limit)
          r = mulib_vfs_read (sys->vfs, path, got, &extra, 1, &more);
      }
    else
      {
#if defined(__linux__)
        int fd, flags = O_RDONLY | O_NONBLOCK | O_NOCTTY;
        struct stat st;
        ssize_t count;
#if defined(O_CLOEXEC)
        flags |= O_CLOEXEC;
#elif defined(__O_CLOEXEC)
        flags |= __O_CLOEXEC;
#endif
        do { fd = open (path, flags); } while (fd < 0 && errno == EINTR);
        if (fd < 0)
          return mulib_sysfs_errno_ (errno);
        if (fstat (fd, &st) < 0)
          r = MULIB_VFS_EIO;
        else if (S_ISDIR (st.st_mode))
          r = MULIB_VFS_EISDIR;
        else if (!S_ISREG (st.st_mode))
          r = MULIB_VFS_ENOTSUP;
        while (!r && got < limit)
          {
            size_t chunk = limit - got;
            if (chunk > (size_t)PTRDIFF_MAX) chunk = (size_t)PTRDIFF_MAX;
            do { count = read (fd, output + got, chunk); }
            while (count < 0 && errno == EINTR);
            if (count < 0) r = MULIB_VFS_EIO;
            else if (!count) break;
            else got += (size_t)count;
          }
        if (!r && got == limit)
          {
            do { count = read (fd, &extra, 1); }
            while (count < 0 && errno == EINTR);
            if (count < 0) r = MULIB_VFS_EIO;
            else more = (size_t)count;
          }
        if (close (fd) && !r) r = MULIB_VFS_EIO;
#else
      r = MULIB_VFS_ENOTSUP;
#endif
      }
    if (!r && more)
      r = MULIB_VFS_ELIMIT;
    if (!r && memchr (output, 0, got))
      r = MULIB_VFS_EFORMAT;
    if (r)
      {
        output[0] = 0;
        return r;
      }
    output[got] = 0;
    *length = got;
    return MULIB_VFS_OK;
  }
  mulib_vfs_result
  mulib_sysfs_write (const mulib_sysfs *sys, const char *relative,
                     const char *data, size_t length)
  {
    char path[MULIB_VFS_PATH_CAP];
    size_t wrote = 0;
    mulib_vfs_result r = mulib_sysfs_resolve (sys, relative, path,
                                             sizeof (path));
    if (r)
      return r;
    if (!data && length)
      return MULIB_VFS_EINVAL;
    if (length > sys->max_bytes || (!sys->vfs && length > PTRDIFF_MAX))
      return MULIB_VFS_ELIMIT;
    if (length && memchr (data, 0, length))
      return MULIB_VFS_EFORMAT;
    if (sys->vfs)
      {
        mulib_vfs_stat info;
        r = mulib_vfs_getstat (sys->vfs, path, &info);
        if (!r && info.kind != MULIB_VFS_FILE)
          r = MULIB_VFS_EISDIR;
        if (!r)
          r = mulib_vfs_write (sys->vfs, path, 0, data, length, &wrote);
      }
    else
      {
#if defined(__linux__)
        int fd, flags = O_WRONLY | O_NONBLOCK | O_NOCTTY;
        ssize_t count = 0;
        struct stat st;
#if defined(O_CLOEXEC)
        flags |= O_CLOEXEC;
#elif defined(__O_CLOEXEC)
        flags |= __O_CLOEXEC;
#endif
        do
          fd = open (path, flags);
        while (fd < 0 && errno == EINTR);
        if (fd < 0)
          return mulib_sysfs_errno_ (errno);
        if (fstat (fd, &st) < 0)
          r = MULIB_VFS_EIO;
        else if (S_ISDIR (st.st_mode))
          r = MULIB_VFS_EISDIR;
        else if (!S_ISREG (st.st_mode))
          r = MULIB_VFS_ENOTSUP;
        if (!r && length)
          {
            do
              count = write (fd, data, length);
            while (count < 0 && errno == EINTR);
          }
        if (!r && count < 0)
          r = MULIB_VFS_EIO;
        else
          wrote = (size_t)count;
        if (close (fd) && !r)
          r = MULIB_VFS_EIO;
#else
      r = MULIB_VFS_ENOTSUP;
#endif
      }
    if (!r && wrote != length)
      r = MULIB_VFS_EIO;
    return r;
  }
  static const char *
  mulib_sysfs_skip_space_ (const char *p)
  {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'
           || *p == '\v' || *p == '\f')
      ++p;
    return p;
  }
  static mulib_vfs_result
  mulib_sysfs_digits_ (const char **cursor, unsigned base, uint64_t limit,
                        uint64_t *value)
  {
    const char *p = *cursor;
    uint64_t n = 0;
    for (;; ++p)
      {
        unsigned digit;
        if (*p >= '0' && *p <= '9')
          digit = (unsigned)(*p - '0');
        else if (*p >= 'a' && *p <= 'f')
          digit = (unsigned)(*p - 'a') + 10;
        else if (*p >= 'A' && *p <= 'F')
          digit = (unsigned)(*p - 'A') + 10;
        else
          break;
        if (digit >= base)
          break;
        if (n > (limit - digit) / base)
          return MULIB_VFS_ELIMIT;
        n = n * base + digit;
      }
    if (p == *cursor)
      return MULIB_VFS_EFORMAT;
    *cursor = p;
    *value = n;
    return MULIB_VFS_OK;
  }
  static mulib_vfs_result
  mulib_sysfs_number_ (const char *text, unsigned base, uint64_t *magnitude,
                        int *negative)
  {
    const char *p = mulib_sysfs_skip_space_ (text);
    uint64_t n, limit = UINT64_MAX;
    mulib_vfs_result r;
    if (negative)
      {
        *negative = 0;
        if (*p == '-' || *p == '+')
          {
            *negative = *p == '-';
            ++p;
          }
        limit = (uint64_t)INT64_MAX + (unsigned)*negative;
      }
    if (base == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
      p += 2;
    r = mulib_sysfs_digits_ (&p, base, limit, &n);
    if (r)
      return r;
    if (*mulib_sysfs_skip_space_ (p))
      return MULIB_VFS_EFORMAT;
    *magnitude = n;
    return MULIB_VFS_OK;
  }
  mulib_vfs_result
  mulib_sysfs_read_i64 (const mulib_sysfs *sys, const char *relative,
                        int64_t *value)
  {
    char text[128];
    size_t n;
    uint64_t magnitude;
    int negative;
    mulib_vfs_result r;
    if (!value)
      return MULIB_VFS_EINVAL;
    r = mulib_sysfs_read (sys, relative, text, sizeof (text), &n);
    if (!r)
      r = mulib_sysfs_number_ (text, 10, &magnitude, &negative);
    if (!r)
      *value = negative ? (magnitude == (uint64_t)INT64_MAX + 1
                               ? INT64_MIN
                               : -(int64_t)magnitude)
                        : (int64_t)magnitude;
    return r;
  }
  static mulib_vfs_result
  mulib_sysfs_read_unsigned_ (const mulib_sysfs *sys, const char *relative,
                               unsigned base, uint64_t *value)
  {
    char text[128];
    size_t n;
    mulib_vfs_result r;
    if (!value)
      return MULIB_VFS_EINVAL;
    r = mulib_sysfs_read (sys, relative, text, sizeof (text), &n);
    if (!r)
      r = mulib_sysfs_number_ (text, base, value, NULL);
    return r;
  }
  mulib_vfs_result
  mulib_sysfs_read_u64 (const mulib_sysfs *sys, const char *relative,
                        uint64_t *value)
  {
    return mulib_sysfs_read_unsigned_ (sys, relative, 10, value);
  }
  mulib_vfs_result
  mulib_sysfs_read_hex_u64 (const mulib_sysfs *sys, const char *relative,
                            uint64_t *value)
  {
    return mulib_sysfs_read_unsigned_ (sys, relative, 16, value);
  }
  mulib_vfs_result
  mulib_sysfs_read_bool (const mulib_sysfs *sys, const char *relative,
                         int *value)
  {
    uint64_t n;
    mulib_vfs_result r;
    if (!value)
      return MULIB_VFS_EINVAL;
    r = mulib_sysfs_read_u64 (sys, relative, &n);
    if (!r && n > 1)
      r = MULIB_VFS_EFORMAT;
    if (!r)
      *value = (int)n;
    return r;
  }
  mulib_vfs_result
  mulib_sysfs_read_devnum (const mulib_sysfs *sys, const char *relative,
                           uint32_t *major_id, uint32_t *minor_id)
  {
    char text[128];
    const char *p;
    size_t n;
    uint64_t major_value, minor_value;
    mulib_vfs_result r;
    if (!major_id || !minor_id || major_id == minor_id)
      return MULIB_VFS_EINVAL;
    r = mulib_sysfs_read (sys, relative, text, sizeof (text), &n);
    if (r)
      return r;
    p = mulib_sysfs_skip_space_ (text);
    r = mulib_sysfs_digits_ (&p, 10, UINT32_MAX, &major_value);
    if (r)
      return r;
    if (*p != ':')
      return MULIB_VFS_EFORMAT;
    ++p;
    r = mulib_sysfs_digits_ (&p, 10, UINT32_MAX, &minor_value);
    if (r)
      return r;
    if (*mulib_sysfs_skip_space_ (p))
      return MULIB_VFS_EFORMAT;
    *major_id = (uint32_t)major_value;
    *minor_id = (uint32_t)minor_value;
    return MULIB_VFS_OK;
  }
  mulib_vfs_result
  mulib_sysfs_write_i64 (const mulib_sysfs *sys, const char *relative,
                         int64_t value)
  {
    char text[32];
    int n = snprintf (text, sizeof (text), "%" PRId64 "\n", value);
    if (n < 0 || (size_t)n >= sizeof (text))
      return MULIB_VFS_EIO;
    return mulib_sysfs_write (sys, relative, text, (size_t)n);
  }
  mulib_vfs_result
  mulib_sysfs_write_u64 (const mulib_sysfs *sys, const char *relative,
                         uint64_t value)
  {
    char text[32];
    int n = snprintf (text, sizeof (text), "%" PRIu64 "\n", value);
    if (n < 0 || (size_t)n >= sizeof (text))
      return MULIB_VFS_EIO;
    return mulib_sysfs_write (sys, relative, text, (size_t)n);
  }
  mulib_vfs_result
  mulib_sysfs_write_bool (const mulib_sysfs *sys, const char *relative,
                          int value)
  {
    if (value != 0 && value != 1)
      return MULIB_VFS_EINVAL;
    return mulib_sysfs_write (sys, relative, value ? "1\n" : "0\n", 2);
  }
#ifdef __cplusplus
}
#endif
#endif
