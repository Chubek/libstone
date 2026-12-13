#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#ifdef __linux__
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int mock_ioctl (int fd, unsigned long request, ...);
#define ioctl mock_ioctl
#define MULIB_IMPL_VFS
#define MULIB_IMPL_DEVFS
#define MULIB_IMPL_SYSFS
#define MULIB_IMPL_EVDEV
#include "mulib-evdev.h"
#undef ioctl
#include <stdarg.h>

static int fail_error, interrupt_once, calls, malformed_bits;
static int supported = 1;
static int sync_fixture;
static unsigned long fail_request;

static int
mock_ioctl (int fd, unsigned long request, ...)
{
  va_list ap;
  void *p;
  (void)fd;
  va_start (ap, request);
  if (request == EVIOCGRAB)
    {
      int enabled = va_arg (ap, int);
      va_end (ap);
      ++calls;
      assert (enabled == 0 || enabled == 1);
      if (interrupt_once)
        { interrupt_once = 0; errno = EINTR; return -1; }
      if (fail_error)
        { errno = fail_error; return -1; }
      return 0;
    }
  p = va_arg (ap, void *);
  va_end (ap);
  ++calls;
  if (interrupt_once)
    { interrupt_once = 0; errno = EINTR; return -1; }
  if (fail_error)
    { errno = fail_error; return -1; }
  if (fail_request == request)
    { errno = ENOTTY; return -1; }
  if (request == EVIOCGVERSION)
    { *(int *)p = 0x10001; return 0; }
#ifdef EVIOCSCLOCKID
  if (request == EVIOCSCLOCKID)
    { assert (*(int *)p == 1); return 0; }
#endif
  if (request == EVIOCGID)
    {
      struct input_id id = { 3, 10, 20, 30 };
      memcpy (p, &id, sizeof id);
      return 0;
    }
  if (sync_fixture && request == EVIOCGBIT (0, sizeof (mulib_evdev_bits)))
    {
      unsigned long *w = p;
      w[0] = (1UL << EV_KEY) | (1UL << EV_ABS);
      return sizeof (*w);
    }
  if (sync_fixture && request == EVIOCGABS (ABS_MT_POSITION_X))
    {
      struct input_absinfo a = { 42, 0, 1000, 0, 0, 0 };
      memcpy (p, &a, sizeof a);
      return 0;
    }
  if (request == EVIOCGBIT (EV_ABS, sizeof (mulib_evdev_bits))
      || request == EVIOCGKEY (sizeof (mulib_evdev_bits))
      || request == EVIOCGPROP (sizeof (mulib_evdev_bits)))
    {
      unsigned long *w = p;
      unsigned b = sizeof (*w) * 8;
      if (supported)
        {
          w[ABS_MT_SLOT / b] |= 1UL << (ABS_MT_SLOT % b);
          w[ABS_MT_POSITION_X / b] |= 1UL << (ABS_MT_POSITION_X % b);
          w[100 / b] |= 1UL << (100 % b);
        }
      return malformed_bits ? 1 : (int)(((100 / b) + 1) * sizeof (*w));
    }
  if (request == EVIOCGABS (ABS_MT_SLOT))
    {
      struct input_absinfo a = { 0, 0, 1, 0, 0, 0 };
      memcpy (p, &a, sizeof a);
      return 0;
    }
  if (_IOC_TYPE (request) == 'E' && _IOC_NR (request) == 0x0a)
    {
      int32_t *v = p;
      assert (_IOC_SIZE (request) == 3 * sizeof (*v));
      assert (v[0] == ABS_MT_POSITION_X);
      v[1] = 123;
      v[2] = -1;
      return 0;
    }
  if (_IOC_TYPE (request) == 'E' && _IOC_NR (request) == 0x06)
    {
      static const char name[] = "mouse";
      size_t n = _IOC_SIZE (request);
      if (n > sizeof name) n = sizeof name;
      memcpy (p, name, n);
      return (int)n;
    }
  errno = ENOTTY;
  return -1;
}

static void
queries (void)
{
  mulib_evdev_bits bits, before;
  mulib_evdev_info info, old;
  int32_t slots[] = { 7, 8 };
  char name[16];
  int prior;
  assert (mulib_evdev_grab (5, 2) == MULIB_VFS_EINVAL);
  interrupt_once = 1;
  calls = 0;
  assert (mulib_evdev_grab (5, 1) == MULIB_VFS_OK && calls == 2);
  assert (mulib_evdev_grab (5, 0) == MULIB_VFS_OK);
  fail_error = EBUSY;
  assert (mulib_evdev_grab (5, 1) == MULIB_VFS_EIO);
  fail_error = 0;
  assert (mulib_evdev_set_clock (5, -1) == MULIB_VFS_EINVAL);
#ifdef EVIOCSCLOCKID
  assert (mulib_evdev_set_clock (5, 1) == MULIB_VFS_OK);
#endif
  memset (&bits, 0xa5, sizeof bits);
  before = bits;
  interrupt_once = 1;
  calls = 0;
  assert (mulib_evdev_capabilities (5, EV_ABS, &bits) == MULIB_VFS_OK);
  assert (calls == 2 && mulib_evdev_has_bit (&bits, 100));
  assert (mulib_evdev_has_bit (&bits, ABS_MT_POSITION_X));
  assert (!mulib_evdev_has_bit (&bits, 101));
  assert (!mulib_evdev_has_bit (NULL, 0));
  assert (!mulib_evdev_has_bit (&bits, MULIB_EVDEV_BIT_COUNT));
  malformed_bits = 1;
  bits = before;
  assert (mulib_evdev_properties (5, &bits) == MULIB_VFS_EFORMAT);
  assert (!memcmp (&bits, &before, sizeof bits));
  malformed_bits = 0;
  assert (mulib_evdev_state (5, EV_KEY, &bits) == MULIB_VFS_OK);
  assert (mulib_evdev_state (5, EV_ABS, &bits) == MULIB_VFS_EINVAL);
  assert (mulib_evdev_get_info (5, &info) == MULIB_VFS_OK);
  assert (info.protocol_version == 0x10001 && info.vendor == 10);
  old = info;
  fail_request = EVIOCGID;
  assert (mulib_evdev_get_info (5, &info) == MULIB_VFS_ENOTSUP);
  assert (!memcmp (&info, &old, sizeof info));
  fail_request = 0;
  fail_error = ENODEV;
  assert (mulib_evdev_get_info (5, &info) == MULIB_VFS_ENOENT);
  assert (!memcmp (&info, &old, sizeof info));
  assert (mulib_evdev_mt_slots (5, ABS_MT_POSITION_X, slots, 2)
          == MULIB_VFS_ENOENT);
  assert (slots[0] == 7 && slots[1] == 8);
  fail_error = 0;
  assert (mulib_evdev_get_string (5, MULIB_EVDEV_NAME, name, sizeof name)
          == MULIB_VFS_OK && !strcmp (name, "mouse"));
  assert (mulib_evdev_get_string (5, MULIB_EVDEV_NAME, name, 3)
          == MULIB_VFS_ELIMIT && !name[0]);
  assert (mulib_evdev_get_string (5, MULIB_EVDEV_UNIQ, name, sizeof name)
          == MULIB_VFS_ENOTSUP && !name[0]);
  assert (mulib_evdev_mt_slots (5, ABS_MT_POSITION_X, slots, 2) == MULIB_VFS_OK);
  assert (slots[0] == 123 && slots[1] == -1);
  fail_request = EVIOCGMTSLOTS (3 * sizeof (int32_t));
  assert (mulib_evdev_mt_slots (5, ABS_MT_POSITION_X, slots, 2) == MULIB_VFS_ENOTSUP);
  assert (slots[0] == 123 && slots[1] == -1);
  fail_request = 0;
  prior = calls;
  assert (mulib_evdev_mt_slots (5, ABS_X, slots, 2) == MULIB_VFS_EINVAL);
  assert (calls == prior);
  assert (mulib_evdev_mt_slots (5, ABS_MT_POSITION_X, slots, 3) == MULIB_VFS_EINVAL);
  supported = 0;
  assert (mulib_evdev_mt_slots (5, ABS_MT_POSITION_X, slots, 2) == MULIB_VFS_ENOTSUP);
  supported = 1;
}

static void
opens (void)
{
  mulib_devfs dev;
  int fd = -7;
  assert (mulib_devfs_init (&dev, NULL) == MULIB_VFS_OK);
  fail_error = ENOTTY;
  assert (mulib_evdev_open (&dev, "null", &fd) == MULIB_VFS_ENOTSUP);
  assert (fd == -7 && errno == ENOTTY);
  fail_error = 0;
  assert (mulib_evdev_open (&dev, "null", &fd) == MULIB_VFS_OK);
  assert ((fcntl (fd, F_GETFL) & O_NONBLOCK) != 0);
  assert ((fcntl (fd, F_GETFD) & FD_CLOEXEC) != 0);
  assert (close (fd) == 0);
}

static void
reads (void)
{
  int fds[2];
  mulib_evdev_native_event_ native[2] = { { 0 }, { 0 } };
  mulib_input_event_t out[2], old[2];
  size_t count = 99;
  assert (pipe (fds) == 0);
  assert (fcntl (fds[0], F_SETFL, O_NONBLOCK) == 0);
  memset (out, 0xa5, sizeof out);
  memcpy (old, out, sizeof out);
  assert (mulib_evdev_read (fds[0], out, 2, &count) == MULIB_VFS_OK && !count);
  native[0].seconds = 12;
  native[0].microseconds = 34;
  native[0].type = EV_KEY;
  native[0].code = KEY_A;
  native[0].value = 1;
  native[1].type = EV_SYN;
  native[1].code = SYN_DROPPED;
  assert (write (fds[1], native, sizeof native) == (ssize_t)sizeof native);
  assert (mulib_evdev_read (fds[0], out, 2, &count) == MULIB_VFS_OK && count == 2);
  assert (out[0].time_us == 12000034 && out[0].code == KEY_A);
  assert (out[1].code == SYN_DROPPED);
  memcpy (old, out, sizeof out);
  native[1].microseconds = 1000000;
  assert (write (fds[1], native, sizeof native) == (ssize_t)sizeof native);
  assert (mulib_evdev_read (fds[0], out, 2, &count) == MULIB_VFS_EFORMAT && !count);
  assert (!memcmp (old, out, sizeof out));
  assert (write (fds[1], native, 1) == 1);
  assert (mulib_evdev_read (fds[0], out, 2, &count) == MULIB_VFS_EFORMAT);
  assert (!memcmp (old, out, sizeof out));
  close (fds[1]);
  assert (mulib_evdev_read (fds[0], out, 2, &count) == MULIB_VFS_ENOENT);
  close (fds[0]);
}

static void
sync_reads (void)
{
  int fds[2];
  mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT;
  mulib_evdev_snapshot snapshot, old;
  mulib_evdev_sync_status status = MULIB_EVDEV_SYNC_EVENT;
  mulib_input_event_t event;
  mulib_evdev_native_event_ records[5] = { { 0 }, { 0 }, { 0 }, { 0 }, { 0 } };
  assert (pipe (fds) == 0);
  assert (fcntl (fds[0], F_SETFL, O_NONBLOCK) == 0);
  sync_fixture = 1;
  records[0].type = EV_SYN; records[0].code = SYN_DROPPED;
  records[1].type = EV_KEY; records[1].code = KEY_A; records[1].value = 1;
  assert (write (fds[1], records, 2 * sizeof records[0]) == 2 * (ssize_t)sizeof records[0]);
  assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
  assert (status == MULIB_EVDEV_SYNC_WAITING && sync.phase == 1);
  records[2].type = EV_SYN; records[2].code = SYN_REPORT;
  records[3].type = EV_KEY; records[3].code = KEY_B; records[3].value = 1;
  assert (write (fds[1], records + 2, 2 * sizeof records[0]) == 2 * (ssize_t)sizeof records[0]);
  memset (&snapshot, 0xa5, sizeof snapshot); old = snapshot;
  fail_request = EVIOCGABS (ABS_MT_POSITION_X);
  assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_ENOTSUP);
  assert (sync.phase == 2 && !memcmp (&snapshot, &old, sizeof old));
  fail_request = 0;
  /* A retry must drain events queued after the failed partial snapshot. */
  records[4].type = EV_ABS; records[4].code = ABS_MT_POSITION_X;
  records[4].value = 7;
  assert (write (fds[1], records + 4, sizeof records[0]) == (ssize_t)sizeof records[0]);
  assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
  assert (status == MULIB_EVDEV_SYNC_SNAPSHOT && snapshot.slot_count == 2);
  assert (snapshot.abs[ABS_MT_POSITION_X].value == 42);
  assert (snapshot.slots[ABS_MT_POSITION_X - ABS_MT_TOUCH_MAJOR][0] == 123);
  assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
  assert (status == MULIB_EVDEV_SYNC_EMPTY);
  assert (write (fds[1], records + 3, sizeof records[0]) == (ssize_t)sizeof records[0]);
  assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
  assert (status == MULIB_EVDEV_SYNC_EVENT && event.code == KEY_B);
  records[0].type = EV_SYN; records[0].code = SYN_DROPPED;
  records[1].type = EV_SYN; records[1].code = SYN_DROPPED;
  records[2].type = EV_SYN; records[2].code = SYN_REPORT;
  records[3].type = EV_KEY; records[3].code = KEY_B;
  assert (write (fds[1], records, 4 * sizeof records[0]) == 4 * (ssize_t)sizeof records[0]);
  assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
  assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
  assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
  assert (status == MULIB_EVDEV_SYNC_EMPTY);
  /* A second drop encountered while draining needs its own report boundary. */
  records[0].type = EV_SYN; records[0].code = SYN_DROPPED;
  records[1].type = EV_SYN; records[1].code = SYN_REPORT;
  records[2].type = EV_SYN; records[2].code = SYN_DROPPED;
  assert (write (fds[1], records, 3 * sizeof records[0]) == 3 * (ssize_t)sizeof records[0]);
  assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
  assert (status == MULIB_EVDEV_SYNC_WAITING && sync.phase == 1);
  records[0].code = SYN_REPORT;
  assert (write (fds[1], records, sizeof records[0]) == (ssize_t)sizeof records[0]);
  assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
  assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
  /* Bound draining even when the queue is busy, then retry. */
  {
    mulib_evdev_native_event_ busy[MULIB_EVDEV_READ_MAX];
    memset (busy, 0, sizeof busy);
    for (size_t i = 0; i < MULIB_EVDEV_READ_MAX; ++i)
      { busy[i].type = EV_ABS; busy[i].code = ABS_X; }
    records[0].code = SYN_DROPPED; records[1].code = SYN_REPORT;
    assert (write (fds[1], records, 2 * sizeof records[0]) == 2 * (ssize_t)sizeof records[0]);
    assert (write (fds[1], busy, sizeof busy) == (ssize_t)sizeof busy);
    assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
    assert (status == MULIB_EVDEV_SYNC_MORE && sync.phase == 2);
    assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
    assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
    /* A continuous pre-boundary stream is also bounded per call. */
    records[0].code = SYN_DROPPED;
    assert (write (fds[1], records, sizeof records[0]) == (ssize_t)sizeof records[0]);
    assert (write (fds[1], busy, sizeof busy) == (ssize_t)sizeof busy);
    assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
    assert (status == MULIB_EVDEV_SYNC_MORE && sync.phase == 1);
    assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
    assert (status == MULIB_EVDEV_SYNC_WAITING && sync.phase == 1);
    records[0].code = SYN_REPORT;
    assert (write (fds[1], records, sizeof records[0]) == (ssize_t)sizeof records[0]);
    assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status) == MULIB_VFS_OK);
    assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
  }
  sync_fixture = 0;
  close (fds[0]); close (fds[1]);
}

int
main (void)
{
  queries ();
  reads ();
  sync_reads ();
  opens ();
  return 0;
}
#else
int main (void) { return 0; }
#endif
