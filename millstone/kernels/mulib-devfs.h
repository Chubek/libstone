/**
 * @file mulib-devfs.h
 * @brief Read-only Linux device-node discovery, identity and opening.
 * @details Define MULIB_IMPL_DEVFS and separately MULIB_IMPL_VFS. The root
 * and its symlink targets must be trusted. See manual/mulib-devfs.md.
 */
#ifndef MULIB_DEVFS_H
#define MULIB_DEVFS_H
#include "mulib-vfs.h"
#ifdef __cplusplus
extern "C"
{
#endif
  typedef struct mulib_devfs
  {
    char root[MULIB_VFS_PATH_CAP];
  } mulib_devfs;
  typedef enum mulib_devfs_kind
  {
    MULIB_DEVFS_ANY = 0,
    MULIB_DEVFS_CHAR = 1,
    MULIB_DEVFS_BLOCK = 2
  } mulib_devfs_kind;
  typedef struct mulib_devfs_device
  {
    uint32_t major_id, minor_id;
    mulib_devfs_kind kind;
  } mulib_devfs_device;
  /** @brief Copy a normalized absolute root, using /dev when root is NULL. */
  mulib_vfs_result mulib_devfs_init (mulib_devfs *dev, const char *root);
  /** @brief Join a nonempty, normalized relative path. Output is unchanged
   * on error; capacity includes the NUL. No filesystem access. */
  mulib_vfs_result mulib_devfs_resolve (const mulib_devfs *dev,
                                        const char *relative, char *output,
                                        size_t capacity);
  /** @brief Follow symlinks and read the target's device identity. A
   * nondirectory non-device target returns EFORMAT; directories give EISDIR.
   * Output changes only on success. */
  mulib_vfs_result mulib_devfs_stat (const mulib_devfs *dev,
                                     const char *relative,
                                     mulib_devfs_device *out);
  /** @brief Read the open descriptor's identity without taking ownership. */
  mulib_vfs_result mulib_devfs_fstat (int fd, mulib_devfs_device *out);
  /** @brief Open a device read-only, nonblocking and close-on-exec.
   * The caller owns *fd on success; on error it is unchanged. */
  mulib_vfs_result mulib_devfs_open (const mulib_devfs *dev,
                                     const char *relative,
                                     mulib_devfs_kind kind, int *fd);
  /** @brief Open as above, requiring this exact type and major:minor.
   * Checks are not a security boundary against a changing or untrusted tree. */
  mulib_vfs_result mulib_devfs_open_device (
      const mulib_devfs *dev, const char *relative,
      const mulib_devfs_device *device, int *fd);
  /** @brief Immediate child name and device identity, borrowed for the
   * callback. A nonzero callback result stops the scan with ECANCELED. */
  typedef int (*mulib_devfs_visit) (void *user, const char *name,
                                    const mulib_devfs_device *device);
  /** @brief Visit device nodes (including symlinks to nodes) in an immediate
   * directory, in filesystem order. NULL relative selects the root. */
  mulib_vfs_result mulib_devfs_list (const mulib_devfs *dev,
                                     const char *relative,
                                     mulib_devfs_kind kind,
                                     mulib_devfs_visit visit, void *user);
  /** @brief Format relative sysfs device path dev/char/M:m or dev/block/M:m.
   * Output is unchanged on error. No filesystem access. */
  mulib_vfs_result mulib_devfs_sysfs_path (const mulib_devfs_device *device,
                                           char *output, size_t capacity);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_DEVFS) && !defined(MULIB_DEVFS_IMPLEMENTED)
#define MULIB_DEVFS_IMPLEMENTED
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#ifdef __linux__
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#endif
#ifdef __cplusplus
extern "C"
{
#endif
  static int
  mulib_devfs_is_kind_ (mulib_devfs_kind kind)
  {
    return kind == MULIB_DEVFS_CHAR || kind == MULIB_DEVFS_BLOCK;
  }
  static size_t
  mulib_devfs_root_length_ (const mulib_devfs *dev)
  {
    const char *end;
    if (!dev || dev->root[0] != '/')
      return 0;
    end = (const char *)memchr (dev->root, 0, sizeof (dev->root));
    return end ? (size_t)(end - dev->root) : 0;
  }
  mulib_vfs_result
  mulib_devfs_init (mulib_devfs *dev, const char *root)
  {
    if (!dev)
      return MULIB_VFS_EINVAL;
    return mulib_vfs_normalize (root ? root : "/dev", dev->root,
                                sizeof (dev->root));
  }
  mulib_vfs_result
  mulib_devfs_resolve (const mulib_devfs *dev, const char *relative,
                       char *output, size_t capacity)
  {
    char joined[MULIB_VFS_PATH_CAP], normalized[MULIB_VFS_PATH_CAP];
    size_t root_length = mulib_devfs_root_length_ (dev), length = 0;
    mulib_vfs_result rc;
    if (!root_length || !relative || !relative[0] || relative[0] == '/'
        || !output || !capacity)
      return MULIB_VFS_EINVAL;
    memcpy (joined, dev->root, root_length);
    if (root_length > 1)
      joined[root_length++] = '/';
    while (length < sizeof (joined) - root_length && relative[length])
      ++length;
    if (length == sizeof (joined) - root_length
        || root_length + length >= capacity)
      return MULIB_VFS_ELIMIT;
    memcpy (joined + root_length, relative, length + 1);
    rc = mulib_vfs_normalize (joined, normalized, sizeof (normalized));
    if (rc)
      return rc;
    if (strcmp (joined, normalized))
      return MULIB_VFS_EINVAL;
    memcpy (output, joined, root_length + length + 1);
    return MULIB_VFS_OK;
  }
  mulib_vfs_result
  mulib_devfs_sysfs_path (const mulib_devfs_device *device, char *output,
                          size_t capacity)
  {
    char path[sizeof ("dev/block/4294967295:4294967295")];
    int n;
    if (!device || !mulib_devfs_is_kind_ (device->kind) || !output
        || !capacity)
      return MULIB_VFS_EINVAL;
    n = snprintf (path, sizeof (path), "dev/%s/%" PRIu32 ":%" PRIu32,
                  device->kind == MULIB_DEVFS_CHAR ? "char" : "block",
                  device->major_id, device->minor_id);
    if (n < 0 || (size_t)n >= sizeof (path))
      return MULIB_VFS_EIO;
    if ((size_t)n >= capacity)
      return MULIB_VFS_ELIMIT;
    memcpy (output, path, (size_t)n + 1);
    return MULIB_VFS_OK;
  }
#ifdef __linux__
  static mulib_vfs_result
  mulib_devfs_errno_ (int error)
  {
    switch (error)
      {
      case ENOENT:
      case ENODEV:
      case ENXIO:
        return MULIB_VFS_ENOENT;
      case ENOTDIR:
        return MULIB_VFS_ENOTDIR;
      case EISDIR:
        return MULIB_VFS_EISDIR;
      case ENAMETOOLONG:
        return MULIB_VFS_ELIMIT;
      case ENOMEM:
        return MULIB_VFS_ENOMEM;
      default:
        return MULIB_VFS_EIO;
      }
  }
  static mulib_vfs_result
  mulib_devfs_identify_ (const struct stat *info, mulib_devfs_device *out)
  {
    mulib_devfs_device device;
    if (S_ISCHR (info->st_mode))
      device.kind = MULIB_DEVFS_CHAR;
    else if (S_ISBLK (info->st_mode))
      device.kind = MULIB_DEVFS_BLOCK;
    else
      return S_ISDIR (info->st_mode) ? MULIB_VFS_EISDIR : MULIB_VFS_EFORMAT;
    device.major_id = major (info->st_rdev);
    device.minor_id = minor (info->st_rdev);
    *out = device;
    return MULIB_VFS_OK;
  }
  static mulib_vfs_result
  mulib_devfs_stat_path_ (const char *path, mulib_devfs_device *out)
  {
    struct stat info;
    int rc;
    do
      rc = stat (path, &info);
    while (rc < 0 && errno == EINTR);
    return rc < 0 ? mulib_devfs_errno_ (errno)
                  : mulib_devfs_identify_ (&info, out);
  }
  static int
  mulib_devfs_same_ (const mulib_devfs_device *a, const mulib_devfs_device *b)
  {
    return a->kind == b->kind && a->major_id == b->major_id
           && a->minor_id == b->minor_id;
  }
#endif
  mulib_vfs_result
  mulib_devfs_stat (const mulib_devfs *dev, const char *relative,
                    mulib_devfs_device *out)
  {
    char path[MULIB_VFS_PATH_CAP];
    mulib_vfs_result rc;
    if (!out)
      return MULIB_VFS_EINVAL;
    rc = mulib_devfs_resolve (dev, relative, path, sizeof (path));
    if (rc)
      return rc;
#ifdef __linux__
    return mulib_devfs_stat_path_ (path, out);
#else
    return MULIB_VFS_ENOTSUP;
#endif
  }
  mulib_vfs_result
  mulib_devfs_fstat (int fd, mulib_devfs_device *out)
  {
    if (fd < 0 || !out)
      return MULIB_VFS_EINVAL;
#ifdef __linux__
    {
      struct stat info;
      int rc;
      do
        rc = fstat (fd, &info);
      while (rc < 0 && errno == EINTR);
      return rc < 0 ? mulib_devfs_errno_ (errno)
                    : mulib_devfs_identify_ (&info, out);
    }
#else
    return MULIB_VFS_ENOTSUP;
#endif
  }
  static mulib_vfs_result
  mulib_devfs_open_ (const mulib_devfs *dev, const char *relative,
                     mulib_devfs_kind kind, const mulib_devfs_device *expected,
                     int *fd)
  {
    char path[MULIB_VFS_PATH_CAP];
    mulib_vfs_result rc;
    if (!fd || (kind != MULIB_DEVFS_ANY && !mulib_devfs_is_kind_ (kind)))
      return MULIB_VFS_EINVAL;
    rc = mulib_devfs_resolve (dev, relative, path, sizeof (path));
    if (rc)
      return rc;
#ifdef __linux__
    {
      mulib_devfs_device before = { 0, 0, MULIB_DEVFS_ANY };
      mulib_devfs_device after = { 0, 0, MULIB_DEVFS_ANY };
      struct stat before_stat, after_stat;
      int handle, flags = O_RDONLY | O_NONBLOCK | O_NOCTTY;
      int stat_rc;
      do
        stat_rc = stat (path, &before_stat);
      while (stat_rc < 0 && errno == EINTR);
      rc = stat_rc < 0 ? mulib_devfs_errno_ (errno)
                       : mulib_devfs_identify_ (&before_stat, &before);
      if (rc)
        return rc;
      if ((kind != MULIB_DEVFS_ANY && kind != before.kind)
          || (expected && !mulib_devfs_same_ (expected, &before)))
        return MULIB_VFS_EFORMAT;
#if defined(O_CLOEXEC)
      flags |= O_CLOEXEC;
#elif defined(__O_CLOEXEC)
      /* glibc hides O_CLOEXEC in strict C mode. */
      flags |= __O_CLOEXEC;
#endif
      do
        handle = open (path, flags);
      while (handle < 0 && errno == EINTR);
      if (handle < 0)
        return mulib_devfs_errno_ (errno);
#if !defined(O_CLOEXEC) && !defined(__O_CLOEXEC)
      if (fcntl (handle, F_SETFD, FD_CLOEXEC) < 0)
        rc = mulib_devfs_errno_ (errno);
#endif
      if (!rc)
        {
          do
            stat_rc = fstat (handle, &after_stat);
          while (stat_rc < 0 && errno == EINTR);
          rc = stat_rc < 0 ? mulib_devfs_errno_ (errno)
                           : mulib_devfs_identify_ (&after_stat, &after);
        }
      if (!rc && (!mulib_devfs_same_ (&before, &after)
                  || before_stat.st_dev != after_stat.st_dev
                  || before_stat.st_ino != after_stat.st_ino))
        rc = MULIB_VFS_EFORMAT;
      if (rc)
        {
          int error = errno;
          (void)close (handle);
          errno = error;
          return rc;
        }
      *fd = handle;
      return MULIB_VFS_OK;
    }
#else
    (void)expected;
    return MULIB_VFS_ENOTSUP;
#endif
  }
  mulib_vfs_result
  mulib_devfs_open (const mulib_devfs *dev, const char *relative,
                    mulib_devfs_kind kind, int *fd)
  {
    return mulib_devfs_open_ (dev, relative, kind, NULL, fd);
  }
  mulib_vfs_result
  mulib_devfs_open_device (const mulib_devfs *dev, const char *relative,
                           const mulib_devfs_device *device, int *fd)
  {
    if (!device || !mulib_devfs_is_kind_ (device->kind))
      return MULIB_VFS_EINVAL;
    return mulib_devfs_open_ (dev, relative, device->kind, device, fd);
  }
  mulib_vfs_result
  mulib_devfs_list (const mulib_devfs *dev, const char *relative,
                    mulib_devfs_kind kind, mulib_devfs_visit visit, void *user)
  {
    char path[MULIB_VFS_PATH_CAP];
    size_t length = mulib_devfs_root_length_ (dev);
    mulib_vfs_result rc;
    if (!length || !visit
        || (kind != MULIB_DEVFS_ANY && !mulib_devfs_is_kind_ (kind)))
      return MULIB_VFS_EINVAL;
    if (relative)
      {
        rc = mulib_devfs_resolve (dev, relative, path, sizeof (path));
        if (rc)
          return rc;
        length = strlen (path);
      }
    else
      memcpy (path, dev->root, length + 1);
#ifdef __linux__
    {
      DIR *directory = opendir (path);
      if (!directory)
        return mulib_devfs_errno_ (errno);
      if (length > 1)
        path[length++] = '/';
      for (;;)
        {
          struct dirent *entry;
          mulib_devfs_device device;
          const unsigned char *p;
          size_t name_length;
          errno = 0;
          entry = readdir (directory);
          if (!entry)
            {
              rc = errno ? mulib_devfs_errno_ (errno) : MULIB_VFS_OK;
              break;
            }
          if (!strcmp (entry->d_name, ".") || !strcmp (entry->d_name, ".."))
            continue;
          for (p = (const unsigned char *)entry->d_name;
               *p >= 32 && *p != 127 && *p != '\\'; ++p)
            ;
          if (*p)
            continue;
          name_length = (size_t)(p - (const unsigned char *)entry->d_name);
          if (name_length >= sizeof (path) - length)
            {
              rc = MULIB_VFS_ELIMIT;
              break;
            }
          memcpy (path + length, entry->d_name, name_length + 1);
          rc = mulib_devfs_stat_path_ (path, &device);
          if (rc == MULIB_VFS_ENOENT || rc == MULIB_VFS_EISDIR
              || rc == MULIB_VFS_EFORMAT)
            continue;
          if (rc)
            break;
          if ((kind == MULIB_DEVFS_ANY || kind == device.kind)
              && visit (user, entry->d_name, &device))
            {
              rc = MULIB_VFS_ECANCELED;
              break;
            }
        }
      if (closedir (directory) < 0 && !rc)
        rc = mulib_devfs_errno_ (errno);
      return rc;
    }
#else
    (void)user;
    return MULIB_VFS_ENOTSUP;
#endif
  }
#ifdef __cplusplus
}
#endif
#endif
