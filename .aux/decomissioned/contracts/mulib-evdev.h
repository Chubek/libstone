/**
 * @file mulib-evdev.h
 * @brief Read-only Linux evdev access through MuLIB devfs and sysfs.
 * @details Define MULIB_IMPL_EVDEV and separately MULIB_IMPL_DEVFS,
 * MULIB_IMPL_SYSFS and MULIB_IMPL_VFS. See manual/mulib-evdev.md.
 */
#ifndef MULIB_EVDEV_H
#define MULIB_EVDEV_H
#include "mulib-devfs.h"
#include "mulib-input.h"
#include "mulib-sysfs.h"
#ifdef __cplusplus
extern "C"
{
#endif
  typedef struct mulib_evdev_info
  {
    uint32_t protocol_version;
    uint16_t bustype, vendor, product, version;
  } mulib_evdev_info;
  typedef enum mulib_evdev_string
  {
    MULIB_EVDEV_NAME,
    MULIB_EVDEV_PHYS,
    MULIB_EVDEV_UNIQ
  } mulib_evdev_string;
  enum
  {
    MULIB_EVDEV_BIT_COUNT = 1024,
    MULIB_EVDEV_READ_MAX = 64,
    MULIB_EVDEV_MT_SLOTS_MAX = 256,
    MULIB_EVDEV_SYNC_RETRY_MAX = 4
  };
  /** @brief Bit n is bytes[n/8] & (1u << (n%8)) on all architectures. */
  typedef struct mulib_evdev_bits
  {
    uint8_t bytes[MULIB_EVDEV_BIT_COUNT / 8];
  } mulib_evdev_bits;
  typedef struct mulib_evdev_absinfo
  {
    int32_t value, minimum, maximum, fuzz, flat, resolution;
  } mulib_evdev_absinfo;
  enum { MULIB_EVDEV_ABS_COUNT = 64, MULIB_EVDEV_MT_AXES = 16 };
  typedef struct mulib_evdev_snapshot
  {
    mulib_evdev_bits types, axes, keys, switches, leds, sounds;
    mulib_evdev_absinfo abs[MULIB_EVDEV_ABS_COUNT];
    size_t slot_count;
    int32_t slots[MULIB_EVDEV_MT_AXES][MULIB_EVDEV_MT_SLOTS_MAX];
  } mulib_evdev_snapshot;
  typedef struct mulib_evdev_sync
  {
    unsigned phase;
    unsigned have_identity, stale, retries, pending, changed;
    uint32_t identity;
    mulib_input_event_t pending_event;
    mulib_evdev_bits changed_keys, changed_axes;
  } mulib_evdev_sync;
  #define MULIB_EVDEV_SYNC_INIT \
    { 0, 0, 0, 0, 0, 0, 0, { 0, 0, 0, 0 }, { { 0 } }, { { 0 } } }
  typedef enum mulib_evdev_sync_status
  {
    MULIB_EVDEV_SYNC_EMPTY, MULIB_EVDEV_SYNC_EVENT, MULIB_EVDEV_SYNC_SNAPSHOT,
    MULIB_EVDEV_SYNC_WAITING, MULIB_EVDEV_SYNC_MORE,
    MULIB_EVDEV_SYNC_UNSTABLE, MULIB_EVDEV_SYNC_STALE
  } mulib_evdev_sync_status;
  /** Stateful single-event reader. Initialize with MULIB_EVDEV_SYNC_INIT.
   * On SNAPSHOT replace tracked state; on failure retry with the same object.
   * MORE requires an immediate retry; WAITING means the queue is empty during
   * recovery. UNSTABLE means the bounded snapshot retry budget was exhausted;
   * retry or close the descriptor. STALE means the device identity changed
   * during recovery; discard tracked state and reopen the device. A stale
   * object keeps returning STALE until it is reinitialized. One event found
   * just after a snapshot is held for the next call so it is not lost.
   * See manual for snapshot races, ownership and unsupported state. */
  mulib_vfs_result mulib_evdev_sync_read (int fd, mulib_evdev_sync *sync,
                                          mulib_input_event_t *event,
                                          mulib_evdev_snapshot *snapshot,
                                          mulib_evdev_sync_status *status);
  /** @brief Copy EV_KEY and EV_ABS codes observed and discarded during the
   * most recent recovery. Returns nonzero if the masks contain any such code.
   * Absent codes were not necessarily unchanged: the kernel can discard them
   * before reporting SYN_DROPPED. NULL output pointers are ignored. This never
   * describes EV_REL or other transient events. */
  unsigned mulib_evdev_sync_changes (const mulib_evdev_sync *sync,
                                     mulib_evdev_bits *keys,
                                     mulib_evdev_bits *axes);
  /** @brief Open a devfs-relative evdev node read-only, nonblocking and
   * close-on-exec. The caller owns *fd on success and closes it with close().
   * *fd is unchanged on failure; a failed protocol probe preserves its errno.
   */
  mulib_vfs_result mulib_evdev_open (const mulib_devfs *dev,
                                     const char *relative, int *fd);
  /** @brief Read from an fd opened by mulib_evdev_open, up to
   * min(capacity, MULIB_EVDEV_READ_MAX) raw events, in
   * order. Capacity is a positive event count. OK with zero count means the
   * queue is empty. ENOENT means the device is gone or revoked. Output
   * events change only on success; count is zero on failure.
   */
  mulib_vfs_result mulib_evdev_read (int fd, mulib_input_event_t *events,
                                     size_t capacity, size_t *count);
  /** @brief Query protocol version and hardware ID; out is unchanged on error. */
  mulib_vfs_result mulib_evdev_get_info (int fd, mulib_evdev_info *out);
  /** @brief Query a NUL-terminated string. Missing strings give ENOENT;
   * insufficient space gives ELIMIT. On error output[0] is NUL if writable.
   */
  mulib_vfs_result mulib_evdev_get_string (int fd, mulib_evdev_string which,
                                           char *output, size_t capacity);
  /** @brief Query supported event types (type 0) or codes for a Linux event
   * type. Types without an EVIOCGBIT code bitmap can return EINVAL.
   */
  mulib_vfs_result mulib_evdev_capabilities (int fd, unsigned type,
                                             mulib_evdev_bits *out);
  /** @brief Query Linux INPUT_PROP_* bits. */
  mulib_vfs_result mulib_evdev_properties (int fd, mulib_evdev_bits *out);
  /** @brief Test a bit. NULL or out-of-range index returns false. */
  int mulib_evdev_has_bit (const mulib_evdev_bits *bits, unsigned bit);
  /** @brief Query current EV_KEY, EV_SW, EV_LED or EV_SND bits. Linux may
   * discard already queued events of that type from this descriptor.
   */
  mulib_vfs_result mulib_evdev_state (int fd, unsigned type,
                                      mulib_evdev_bits *out);
  /** @brief Query current value and limits of a supported EV_ABS code. */
  mulib_vfs_result mulib_evdev_get_absinfo (int fd, unsigned code,
                                            mulib_evdev_absinfo *out);
  /** @brief Get the first count type-B multitouch slot values for an
   * ABS_MT_* code. Count must fit the device's advertised slot range and
   * MULIB_EVDEV_MT_SLOTS_MAX. Output is unchanged on failure.
   */
  mulib_vfs_result mulib_evdev_mt_slots (int fd, unsigned code,
                                          int32_t *out, size_t count);
  /** @brief Acquire or release EVIOCGRAB. An enabled grab diverts input from
   * other consumers; closing the descriptor also releases it. */
  mulib_vfs_result mulib_evdev_grab (int fd, int enabled);
  /** @brief Set the kernel event timestamp clock using EVIOCSCLOCKID. Pass a
   * Linux CLOCK_* value; changes affect future events on this descriptor. */
  mulib_vfs_result mulib_evdev_set_clock (int fd, int clock_id);
  /** @brief Return the sysfs-rooted dev/char/M:m path for a character fd,
   * after checking its dev attribute. This does not probe for evdev support.
   * Capacity includes NUL; output is unchanged on failure. The returned path
   * can contain a symlink.
   */
  mulib_vfs_result mulib_evdev_sysfs_path (const mulib_sysfs *sys, int fd,
                                           char *output, size_t capacity);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_EVDEV) && !defined(MULIB_EVDEV_IMPLEMENTED)
#define MULIB_EVDEV_IMPLEMENTED
#if defined(__linux__)
#if defined(__has_include)
#if __has_include(<linux/input.h>)
#define MULIB_EVDEV_NATIVE_
#endif
#else
#define MULIB_EVDEV_NATIVE_
#endif
#endif
#ifdef MULIB_EVDEV_NATIVE_
#include <errno.h>
#include <limits.h>
#include <linux/input.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif
#ifdef __cplusplus
extern "C"
{
#endif
#ifdef MULIB_EVDEV_NATIVE_
  /* Mirror the kernel's wire layout rather than libc's timeval.
   * __kernel_ulong_t remains 32 bits for ordinary 32-bit time64 builds
   * and is 64 bits for x86 x32, which uses native 64-bit event times. */
  typedef struct mulib_evdev_native_event_
  {
    __kernel_ulong_t seconds;
#if defined(__sparc__) && defined(__arch64__)
    uint32_t microseconds, padding;
#else
    __kernel_ulong_t microseconds;
#endif
    uint16_t type, code;
    int32_t value;
  } mulib_evdev_native_event_;

  static mulib_vfs_result
  mulib_evdev_error_ (int error)
  {
    switch (error)
      {
      case ENOENT:
      case ENODEV:
      case ENXIO:
        return MULIB_VFS_ENOENT;
      case EINVAL:
        return MULIB_VFS_EINVAL;
      case ENOTTY:
      case ENOSYS:
      case EOPNOTSUPP:
        return MULIB_VFS_ENOTSUP;
      case ENOMEM:
        return MULIB_VFS_ENOMEM;
      default:
        return MULIB_VFS_EIO;
      }
  }

  static int
  mulib_evdev_ioctl_ (int fd, unsigned long request, void *output)
  {
    int n;
    do
      n = ioctl (fd, request, output);
    while (n < 0 && errno == EINTR);
    return n;
  }

  static mulib_vfs_result
  mulib_evdev_get_bits_ (int fd, unsigned long request, mulib_evdev_bits *out)
  {
    unsigned long words[sizeof (out->bytes) / sizeof (unsigned long)] = { 0 };
    const unsigned word_size = sizeof (words[0]);
    int n = mulib_evdev_ioctl_ (fd, request, words);
    if (n < 0)
      return mulib_evdev_error_ (errno);
    if ((size_t)n > sizeof (words) || (unsigned)n % word_size)
      return MULIB_VFS_EFORMAT;
    for (unsigned i = 0; i < sizeof (out->bytes); ++i)
      out->bytes[i] = (uint8_t)(words[i / word_size]
                                >> ((i % word_size) * CHAR_BIT));
    return MULIB_VFS_OK;
  }
#endif

  mulib_vfs_result
  mulib_evdev_open (const mulib_devfs *dev, const char *relative, int *out)
  {
    if (!dev || !relative || !out)
      return MULIB_VFS_EINVAL;
#ifdef MULIB_EVDEV_NATIVE_
    int fd, version;
    mulib_vfs_result r = mulib_devfs_open (dev, relative, MULIB_DEVFS_CHAR, &fd);
    if (r)
      return r;
    if (mulib_evdev_ioctl_ (fd, EVIOCGVERSION, &version) < 0)
      {
        int error = errno;
        (void)close (fd);
        errno = error;
        return mulib_evdev_error_ (error);
      }
    *out = fd;
    return MULIB_VFS_OK;
#else
    return MULIB_VFS_ENOTSUP;
#endif
  }

  mulib_vfs_result
  mulib_evdev_read (int fd, mulib_input_event_t *out, size_t capacity,
                    size_t *count)
  {
    if (count)
      *count = 0;
    if (fd < 0 || !out || !capacity || !count)
      return MULIB_VFS_EINVAL;
#ifdef MULIB_EVDEV_NATIVE_
    mulib_evdev_native_event_ native[MULIB_EVDEV_READ_MAX];
    mulib_input_event_t events[MULIB_EVDEV_READ_MAX];
    size_t records;
    ssize_t n;
    if (capacity > MULIB_EVDEV_READ_MAX)
      capacity = MULIB_EVDEV_READ_MAX;
    do
      n = read (fd, native, capacity * sizeof (native[0]));
    while (n < 0 && errno == EINTR);
    if (n < 0)
      return errno == EAGAIN || errno == EWOULDBLOCK
                 ? MULIB_VFS_OK : mulib_evdev_error_ (errno);
    if (!n)
      return MULIB_VFS_ENOENT;
    if ((size_t)n > capacity * sizeof (native[0])
        || (size_t)n % sizeof (native[0]))
      return MULIB_VFS_EFORMAT;
    records = (size_t)n / sizeof (native[0]);
    for (size_t i = 0; i < records; ++i)
      {
        uint64_t sec = (uint64_t)native[i].seconds;
        uint64_t usec = (uint64_t)native[i].microseconds;
        if (usec >= 1000000 || sec > (UINT64_MAX - usec) / 1000000)
          return MULIB_VFS_EFORMAT;
        events[i].time_us = sec * 1000000 + usec;
        events[i].type = native[i].type;
        events[i].code = native[i].code;
        events[i].value = native[i].value;
      }
    memcpy (out, events, records * sizeof (events[0]));
    *count = records;
    return MULIB_VFS_OK;
#else
    return MULIB_VFS_ENOTSUP;
#endif
  }

  mulib_vfs_result
  mulib_evdev_get_info (int fd, mulib_evdev_info *out)
  {
    if (fd < 0 || !out)
      return MULIB_VFS_EINVAL;
#ifdef MULIB_EVDEV_NATIVE_
    int version;
    struct input_id id;
    if (mulib_evdev_ioctl_ (fd, EVIOCGVERSION, &version) < 0
        || mulib_evdev_ioctl_ (fd, EVIOCGID, &id) < 0)
      return mulib_evdev_error_ (errno);
    out->protocol_version = (uint32_t)version;
    out->bustype = id.bustype;
    out->vendor = id.vendor;
    out->product = id.product;
    out->version = id.version;
    return MULIB_VFS_OK;
#else
    return MULIB_VFS_ENOTSUP;
#endif
  }

  mulib_vfs_result
  mulib_evdev_get_string (int fd, mulib_evdev_string which, char *out,
                          size_t capacity)
  {
    if (out && capacity)
      out[0] = '\0';
    if (fd < 0 || !out || !capacity
        || (which != MULIB_EVDEV_NAME && which != MULIB_EVDEV_PHYS
            && which != MULIB_EVDEV_UNIQ))
      return MULIB_VFS_EINVAL;
#ifdef MULIB_EVDEV_NATIVE_
    unsigned long request;
    int n;
    if (capacity > _IOC_SIZEMASK)
      capacity = _IOC_SIZEMASK;
    switch (which)
      {
      case MULIB_EVDEV_NAME: request = EVIOCGNAME (capacity); break;
      case MULIB_EVDEV_PHYS: request = EVIOCGPHYS (capacity); break;
      default: request = EVIOCGUNIQ (capacity); break;
      }
    n = mulib_evdev_ioctl_ (fd, request, out);
    if (n < 0)
      {
        out[0] = '\0';
        return mulib_evdev_error_ (errno);
      }
    if (n > 0 && (size_t)n <= capacity && out[n - 1] == '\0')
      return MULIB_VFS_OK;
    out[0] = '\0';
    return (size_t)n == capacity ? MULIB_VFS_ELIMIT : MULIB_VFS_EFORMAT;
#else
    return MULIB_VFS_ENOTSUP;
#endif
  }

  mulib_vfs_result
  mulib_evdev_capabilities (int fd, unsigned type, mulib_evdev_bits *out)
  {
    if (fd < 0 || !out)
      return MULIB_VFS_EINVAL;
#ifdef MULIB_EVDEV_NATIVE_
    if (type > EV_MAX)
      return MULIB_VFS_EINVAL;
    return mulib_evdev_get_bits_ (fd, EVIOCGBIT (type, sizeof (out->bytes)),
                                  out);
#else
    (void)type;
    return MULIB_VFS_ENOTSUP;
#endif
  }

  mulib_vfs_result
  mulib_evdev_properties (int fd, mulib_evdev_bits *out)
  {
    if (fd < 0 || !out)
      return MULIB_VFS_EINVAL;
#if defined(MULIB_EVDEV_NATIVE_) && defined(EVIOCGPROP)
    return mulib_evdev_get_bits_ (fd, EVIOCGPROP (sizeof (out->bytes)), out);
#else
    return MULIB_VFS_ENOTSUP;
#endif
  }

  int
  mulib_evdev_has_bit (const mulib_evdev_bits *bits, unsigned bit)
  {
    return bits && bit < MULIB_EVDEV_BIT_COUNT
           && (bits->bytes[bit / 8] & (1u << (bit % 8))) != 0;
  }

  mulib_vfs_result
  mulib_evdev_state (int fd, unsigned type, mulib_evdev_bits *out)
  {
    if (fd < 0 || !out)
      return MULIB_VFS_EINVAL;
#ifdef MULIB_EVDEV_NATIVE_
    unsigned long request;
    switch (type)
      {
      case EV_KEY: request = EVIOCGKEY (sizeof (out->bytes)); break;
      case EV_SW: request = EVIOCGSW (sizeof (out->bytes)); break;
      case EV_LED: request = EVIOCGLED (sizeof (out->bytes)); break;
      case EV_SND: request = EVIOCGSND (sizeof (out->bytes)); break;
      default: return MULIB_VFS_EINVAL;
      }
    return mulib_evdev_get_bits_ (fd, request, out);
#else
    (void)type;
    return MULIB_VFS_ENOTSUP;
#endif
  }

  mulib_vfs_result
  mulib_evdev_get_absinfo (int fd, unsigned code, mulib_evdev_absinfo *out)
  {
    if (fd < 0 || !out)
      return MULIB_VFS_EINVAL;
#ifdef MULIB_EVDEV_NATIVE_
    mulib_evdev_bits axes;
    struct input_absinfo absinfo;
    mulib_vfs_result r;
    if (code > ABS_MAX)
      return MULIB_VFS_EINVAL;
    r = mulib_evdev_capabilities (fd, EV_ABS, &axes);
    if (r)
      return r;
    if (!mulib_evdev_has_bit (&axes, code))
      return MULIB_VFS_ENOTSUP;
    if (mulib_evdev_ioctl_ (fd, EVIOCGABS (code), &absinfo) < 0)
      return mulib_evdev_error_ (errno);
    out->value = absinfo.value;
    out->minimum = absinfo.minimum;
    out->maximum = absinfo.maximum;
    out->fuzz = absinfo.fuzz;
    out->flat = absinfo.flat;
    out->resolution = absinfo.resolution;
    return MULIB_VFS_OK;
#else
    (void)code;
    return MULIB_VFS_ENOTSUP;
#endif
  }

  mulib_vfs_result
  mulib_evdev_mt_slots (int fd, unsigned code, int32_t *out, size_t count)
  {
    if (fd < 0 || !out || !count || count > MULIB_EVDEV_MT_SLOTS_MAX)
      return MULIB_VFS_EINVAL;
#if defined(MULIB_EVDEV_NATIVE_) && defined(EVIOCGMTSLOTS)
    int32_t values[MULIB_EVDEV_MT_SLOTS_MAX + 1] = { 0 };
    struct input_absinfo slot;
    mulib_evdev_bits axes;
    mulib_vfs_result r;
    if (code < ABS_MT_TOUCH_MAJOR || code > ABS_MT_TOOL_Y)
      return MULIB_VFS_EINVAL;
    r = mulib_evdev_capabilities (fd, EV_ABS, &axes);
    if (r)
      return r;
    if (!mulib_evdev_has_bit (&axes, code)
        || !mulib_evdev_has_bit (&axes, ABS_MT_SLOT))
      return MULIB_VFS_ENOTSUP;
    if (mulib_evdev_ioctl_ (fd, EVIOCGABS (ABS_MT_SLOT), &slot) < 0)
      return mulib_evdev_error_ (errno);
    if (slot.minimum != 0 || slot.maximum < 0)
      return MULIB_VFS_EFORMAT;
    if (count > (uint64_t)(uint32_t)slot.maximum + 1)
      return MULIB_VFS_EINVAL;
    values[0] = (int32_t)code;
    if (mulib_evdev_ioctl_ (fd, EVIOCGMTSLOTS ((count + 1) * sizeof (values[0])),
                            values) < 0)
      return mulib_evdev_error_ (errno);
    memcpy (out, values + 1, count * sizeof (*out));
    return MULIB_VFS_OK;
#else
    (void)code;
    return MULIB_VFS_ENOTSUP;
#endif
  }

#ifdef MULIB_EVDEV_NATIVE_
  static mulib_vfs_result
  mulib_evdev_snapshot_ (int fd, mulib_evdev_snapshot *out)
  {
    mulib_evdev_snapshot s;
    mulib_vfs_result r;
    const unsigned types[] = { EV_KEY, EV_SW, EV_LED, EV_SND };
    mulib_evdev_bits *states[] = { &s.keys, &s.switches, &s.leds, &s.sounds };
    memset (&s, 0, sizeof s);
    r = mulib_evdev_capabilities (fd, 0, &s.types);
    if (r) return r;
    for (size_t i = 0; i < sizeof types / sizeof types[0]; ++i)
      if (mulib_evdev_has_bit (&s.types, types[i]))
        {
          r = mulib_evdev_state (fd, types[i], states[i]);
          if (r) return r;
        }
    if (mulib_evdev_has_bit (&s.types, EV_ABS))
      {
        r = mulib_evdev_capabilities (fd, EV_ABS, &s.axes);
        if (r) return r;
        for (unsigned i = 0; i < MULIB_EVDEV_ABS_COUNT; ++i)
          if (mulib_evdev_has_bit (&s.axes, i))
            {
              r = mulib_evdev_get_absinfo (fd, i, &s.abs[i]);
              if (r) return r;
            }
        if (mulib_evdev_has_bit (&s.axes, ABS_MT_SLOT))
          {
            mulib_evdev_absinfo *a = &s.abs[ABS_MT_SLOT];
            if (a->minimum != 0 || a->maximum < 0)
              return MULIB_VFS_EFORMAT;
            if ((uint64_t)(uint32_t)a->maximum + 1 > MULIB_EVDEV_MT_SLOTS_MAX)
              return MULIB_VFS_ELIMIT;
            s.slot_count = (size_t)a->maximum + 1;
            for (unsigned i = 0; i <= ABS_MT_TOOL_Y - ABS_MT_TOUCH_MAJOR; ++i)
              if (mulib_evdev_has_bit (&s.axes, ABS_MT_TOUCH_MAJOR + i))
                {
                  r = mulib_evdev_mt_slots (fd, ABS_MT_TOUCH_MAJOR + i,
                                            s.slots[i], s.slot_count);
                  if (r) return r;
                }
          }
      }
    *out = s;
    return MULIB_VFS_OK;
  }

  enum { MULIB_EVDEV_IDENTITY_CAP_ = 64 };

  static uint32_t
  mulib_evdev_hash_ (uint32_t hash, const void *data, size_t length)
  {
    const uint8_t *bytes = (const uint8_t *)data;
    while (length--)
      {
        hash ^= *bytes++;
        hash *= 16777619u;
      }
    return hash;
  }

  /* Best effort: a failed identity query only disables generation comparison;
   * it never fails recovery by itself. Distinguish present, absent,
   * unsupported and truncated strings so repeated queries of one device hash
   * identically. */
  static void
  mulib_evdev_identity_ (int fd, uint32_t *out, unsigned *known)
  {
    const mulib_evdev_string which[] = { MULIB_EVDEV_NAME, MULIB_EVDEV_PHYS,
                                         MULIB_EVDEV_UNIQ };
    mulib_evdev_info info;
    char text[MULIB_EVDEV_IDENTITY_CAP_];
    uint32_t hash = 2166136261u;
    *known = 0;
    if (mulib_evdev_get_info (fd, &info))
      return;
    hash = mulib_evdev_hash_ (hash, &info.protocol_version,
                              sizeof info.protocol_version);
    hash = mulib_evdev_hash_ (hash, &info.bustype, sizeof info.bustype);
    hash = mulib_evdev_hash_ (hash, &info.vendor, sizeof info.vendor);
    hash = mulib_evdev_hash_ (hash, &info.product, sizeof info.product);
    hash = mulib_evdev_hash_ (hash, &info.version, sizeof info.version);
    for (size_t i = 0; i < sizeof which / sizeof which[0]; ++i)
      {
        mulib_vfs_result r = mulib_evdev_get_string (fd, which[i], text,
                                                     sizeof text);
        char marker;
        switch (r)
          {
          case MULIB_VFS_OK: marker = 'S'; break;
          case MULIB_VFS_ENOENT: marker = 'A'; break;
          case MULIB_VFS_ENOTSUP: marker = 'U'; break;
          case MULIB_VFS_ELIMIT: marker = 'T'; break;
          default: return; /* unstable query: do not compare this capture */
          }
        hash = mulib_evdev_hash_ (hash, &marker, 1);
        if (r == MULIB_VFS_OK)
          hash = mulib_evdev_hash_ (hash, text, strlen (text));
      }
    *out = hash;
    *known = 1;
  }

  /* Return nonzero when a known identity differs from the captured one.
   * Capture lazily so an initially unavailable query can still be compared
   * on a later attempt. */
  static int
  mulib_evdev_identity_verify_ (int fd, mulib_evdev_sync *sync)
  {
    uint32_t identity;
    unsigned known;
    mulib_evdev_identity_ (fd, &identity, &known);
    if (!known)
      return 0;
    if (!sync->have_identity)
      {
        sync->identity = identity;
        sync->have_identity = 1;
        return 0;
      }
    return identity != sync->identity;
  }

  static void
  mulib_evdev_changes_reset_ (mulib_evdev_sync *sync)
  {
    memset (sync->changed_keys.bytes, 0, sizeof sync->changed_keys.bytes);
    memset (sync->changed_axes.bytes, 0, sizeof sync->changed_axes.bytes);
    sync->changed = 0;
  }

  /* Remember codes whose events were consumed and discarded by recovery.
   * This is evidence of a change, not a guarantee of completeness, and it
   * never covers EV_REL. */
  static void
  mulib_evdev_changes_note_ (mulib_evdev_sync *sync,
                             const mulib_input_event_t *event)
  {
    mulib_evdev_bits *bits;
    if (event->code >= MULIB_EVDEV_BIT_COUNT)
      return;
    if (event->type == EV_KEY)
      bits = &sync->changed_keys;
    else if (event->type == EV_ABS)
      bits = &sync->changed_axes;
    else
      return;
    bits->bytes[event->code / 8] |= (uint8_t)(1u << (event->code % 8));
    sync->changed = 1;
  }

  static void
  mulib_evdev_mark_stale_ (mulib_evdev_sync *sync)
  {
    sync->phase = 0;
    sync->stale = 1;
    sync->pending = 0;
    sync->retries = 0;
    sync->have_identity = 0;
    sync->identity = 0;
    mulib_evdev_changes_reset_ (sync);
  }
#endif

  unsigned
  mulib_evdev_sync_changes (const mulib_evdev_sync *sync,
                            mulib_evdev_bits *keys, mulib_evdev_bits *axes)
  {
    if (!sync)
      return 0;
    if (keys)
      *keys = sync->changed_keys;
    if (axes)
      *axes = sync->changed_axes;
    return sync->changed != 0;
  }

  mulib_vfs_result
  mulib_evdev_sync_read (int fd, mulib_evdev_sync *sync,
                         mulib_input_event_t *event,
                         mulib_evdev_snapshot *snapshot,
                         mulib_evdev_sync_status *status)
  {
    if (fd < 0 || !sync || !event || !snapshot || !status || sync->phase > 2)
      return MULIB_VFS_EINVAL;
#ifdef MULIB_EVDEV_NATIVE_
    size_t recovery_reads = 0;
    for (;;)
      {
        mulib_vfs_result r;
        mulib_input_event_t e;
        size_t count;
        if (sync->stale)
          {
            *status = MULIB_EVDEV_SYNC_STALE;
            return MULIB_VFS_OK;
          }
        if (sync->pending)
          {
            *event = sync->pending_event;
            sync->pending = 0;
            *status = MULIB_EVDEV_SYNC_EVENT;
            return MULIB_VFS_OK;
          }
        if (sync->phase && recovery_reads == MULIB_EVDEV_READ_MAX)
          {
            *status = MULIB_EVDEV_SYNC_MORE;
            return MULIB_VFS_OK;
          }
        if (sync->phase == 2)
          {
            r = mulib_evdev_read (fd, &e, 1, &count);
            if (r) return r;
            if (count)
              {
                ++recovery_reads;
                if (e.type == EV_SYN && e.code == SYN_DROPPED)
                  {
                    sync->phase = 1;
                    continue;
                  }
                mulib_evdev_changes_note_ (sync, &e);
                continue;
              }
            /* The stream is at a report boundary and the queue is empty.
             * Verify the device generation, query state, then check again
             * for a drop that raced the ioctls before publishing. */
            {
              mulib_evdev_snapshot s;
              if (mulib_evdev_identity_verify_ (fd, sync))
                {
                  mulib_evdev_mark_stale_ (sync);
                  *status = MULIB_EVDEV_SYNC_STALE;
                  return MULIB_VFS_OK;
                }
              r = mulib_evdev_snapshot_ (fd, &s);
              if (r) return r;
              if (mulib_evdev_identity_verify_ (fd, sync))
                {
                  mulib_evdev_mark_stale_ (sync);
                  *status = MULIB_EVDEV_SYNC_STALE;
                  return MULIB_VFS_OK;
                }
              r = mulib_evdev_read (fd, &e, 1, &count);
              if (r) return r;
              if (count)
                {
                  ++recovery_reads;
                  if (e.type == EV_SYN && e.code == SYN_DROPPED)
                    {
                      if (++sync->retries >= MULIB_EVDEV_SYNC_RETRY_MAX)
                        {
                          sync->retries = 0;
                          sync->phase = 1;
                          *status = MULIB_EVDEV_SYNC_UNSTABLE;
                          return MULIB_VFS_OK;
                        }
                      sync->phase = 1;
                      continue;
                    }
                  /* Arrived after the snapshot was formed. Hold it for the
                   * next call rather than losing or reordering it. */
                  sync->pending_event = e;
                  sync->pending = 1;
                }
              *snapshot = s;
              sync->phase = 0;
              sync->retries = 0;
              sync->have_identity = 0;
              sync->identity = 0;
              *status = MULIB_EVDEV_SYNC_SNAPSHOT;
              return MULIB_VFS_OK;
            }
          }
        r = mulib_evdev_read (fd, &e, 1, &count);
        if (r) return r;
        if (!count)
          {
            *status = sync->phase ? MULIB_EVDEV_SYNC_WAITING
                                  : MULIB_EVDEV_SYNC_EMPTY;
            return MULIB_VFS_OK;
          }
        if (e.type == EV_SYN && e.code == SYN_DROPPED)
          {
            ++recovery_reads;
            if (!sync->phase)
              {
                mulib_evdev_changes_reset_ (sync);
                sync->retries = 0;
                sync->have_identity = 0;
                (void)mulib_evdev_identity_verify_ (fd, sync);
              }
            sync->phase = 1;
            continue;
          }
        if (sync->phase == 1)
          {
            ++recovery_reads;
            mulib_evdev_changes_note_ (sync, &e);
            if (e.type == EV_SYN && e.code == SYN_REPORT)
              sync->phase = 2;
            continue;
          }
        *event = e;
        *status = MULIB_EVDEV_SYNC_EVENT;
        return MULIB_VFS_OK;
      }
#else
    (void)event;
    (void)snapshot;
    (void)status;
    return MULIB_VFS_ENOTSUP;
#endif
  }

  mulib_vfs_result
  mulib_evdev_grab (int fd, int enabled)
  {
    if (fd < 0 || (enabled != 0 && enabled != 1))
      return MULIB_VFS_EINVAL;
#ifdef MULIB_EVDEV_NATIVE_
    {
      int rc;
      do
        rc = ioctl (fd, EVIOCGRAB, enabled);
      while (rc < 0 && errno == EINTR);
      return rc < 0 ? mulib_evdev_error_ (errno) : MULIB_VFS_OK;
    }
#else
    return MULIB_VFS_ENOTSUP;
#endif
  }
  mulib_vfs_result
  mulib_evdev_set_clock (int fd, int clock_id)
  {
    if (fd < 0 || clock_id < 0)
      return MULIB_VFS_EINVAL;
#if defined(MULIB_EVDEV_NATIVE_) && defined(EVIOCSCLOCKID)
    if (mulib_evdev_ioctl_ (fd, EVIOCSCLOCKID, &clock_id) < 0)
      return mulib_evdev_error_ (errno);
    return MULIB_VFS_OK;
#else
    return MULIB_VFS_ENOTSUP;
#endif
  }

  mulib_vfs_result
  mulib_evdev_sysfs_path (const mulib_sysfs *sys, int fd, char *out,
                          size_t capacity)
  {
    if (!sys || fd < 0 || !out || !capacity)
      return MULIB_VFS_EINVAL;
#ifdef MULIB_EVDEV_NATIVE_
    mulib_devfs_device device;
    char relative[sizeof ("dev/char/4294967295:4294967295/dev")];
    const char suffix[] = "/dev";
    uint32_t major_id, minor_id;
    size_t length;
    mulib_vfs_result r = mulib_devfs_fstat (fd, &device);
    if (r)
      return r;
    if (device.kind != MULIB_DEVFS_CHAR)
      return MULIB_VFS_EFORMAT;
    r = mulib_devfs_sysfs_path (&device, relative,
                               sizeof (relative) - (sizeof (suffix) - 1));
    if (r)
      return r;
    length = strlen (relative);
    memcpy (relative + length, suffix, sizeof (suffix));
    r = mulib_sysfs_read_devnum (sys, relative, &major_id, &minor_id);
    if (r)
      return r;
    if (major_id != device.major_id || minor_id != device.minor_id)
      return MULIB_VFS_EFORMAT;
    relative[length] = '\0';
    return mulib_sysfs_resolve (sys, relative, out, capacity);
#else
    return MULIB_VFS_ENOTSUP;
#endif
  }
#ifdef __cplusplus
}
#endif
#ifdef MULIB_EVDEV_NATIVE_
#undef MULIB_EVDEV_NATIVE_
#endif
#endif
