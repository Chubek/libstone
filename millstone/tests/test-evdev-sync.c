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

static int event_fd = -1;
static int inject_drops, inject_keys, change_generation;
static unsigned generation;
static unsigned long fail_request;

/* Write fixture records from inside an ioctl, simulating events that arrive
 * while the snapshot is being queried. */
static void
inject_now (void)
{
  mulib_evdev_native_event_ records[2];
  size_t count = 0;
  memset (records, 0, sizeof records);
  if (inject_drops)
    {
      records[count].type = EV_SYN;
      records[count].code = SYN_DROPPED;
      ++count;
      records[count].type = EV_SYN;
      records[count].code = SYN_REPORT;
      ++count;
      --inject_drops;
    }
  else if (inject_keys)
    {
      records[count].type = EV_KEY;
      records[count].code = KEY_B;
      records[count].value = 1;
      ++count;
      --inject_keys;
    }
  else
    return;
  assert (event_fd >= 0);
  assert (write (event_fd, records, count * sizeof records[0])
          == (ssize_t)(count * sizeof records[0]));
  if (change_generation)
    ++generation;
}

static int
mock_ioctl (int fd, unsigned long request, ...)
{
  va_list ap;
  void *p;
  unsigned long *words;
  (void)fd;
  va_start (ap, request);
  p = va_arg (ap, void *);
  va_end (ap);
  if (fail_request == request)
    {
      errno = ENOTTY;
      return -1;
    }
  if (request == EVIOCGVERSION)
    {
      *(int *)p = 0x10001;
      return 0;
    }
  if (request == EVIOCGID)
    {
      struct input_id id = { 3, 10, (uint16_t)(20 + generation), 30 };
      memcpy (p, &id, sizeof id);
      return 0;
    }
  if (request == EVIOCGBIT (0, sizeof (mulib_evdev_bits)))
    {
      words = p;
      words[0] = (1UL << EV_KEY) | (1UL << EV_ABS) | (1UL << EV_REL);
      return sizeof (words[0]);
    }
  if (request == EVIOCGBIT (EV_ABS, sizeof (mulib_evdev_bits)))
    {
      unsigned b = sizeof (unsigned long) * 8;
      words = p;
      words[ABS_X / b] |= 1UL << (ABS_X % b);
      return (int)(((ABS_X / b) + 1) * sizeof (words[0]));
    }
  if (request == EVIOCGKEY (sizeof (mulib_evdev_bits)))
    {
      memset (p, 0, sizeof (mulib_evdev_bits));
      return sizeof (unsigned long);
    }
  if (request == EVIOCGABS (ABS_X))
    {
      struct input_absinfo absinfo = { 7, 0, 1000, 0, 0, 0 };
      memcpy (p, &absinfo, sizeof absinfo);
      inject_now ();
      return 0;
    }
  if (_IOC_TYPE (request) == 'E' && _IOC_NR (request) == 0x06)
    {
      static const char name[] = "synctest";
      size_t n = _IOC_SIZE (request);
      if (n > sizeof name)
        n = sizeof name;
      memcpy (p, name, n);
      return (int)n;
    }
  errno = ENOTTY;
  return -1;
}

static void
open_fixture (int fds[2])
{
  assert (pipe (fds) == 0);
  assert (fcntl (fds[0], F_SETFL, O_NONBLOCK) == 0);
  event_fd = fds[1];
  inject_drops = inject_keys = change_generation = 0;
  generation = 0;
  fail_request = 0;
}

static void
close_fixture (int fds[2])
{
  event_fd = -1;
  assert (close (fds[0]) == 0);
  assert (close (fds[1]) == 0);
}

static void
make_event (mulib_evdev_native_event_ *event, uint16_t type, uint16_t code,
            int32_t value)
{
  memset (event, 0, sizeof *event);
  event->type = type;
  event->code = code;
  event->value = value;
}

static void
queue (const mulib_evdev_native_event_ *records, size_t count)
{
  assert (write (event_fd, records, count * sizeof records[0])
          == (ssize_t)(count * sizeof records[0]));
}

static void
queue_busy (size_t count)
{
  mulib_evdev_native_event_ events[MULIB_EVDEV_READ_MAX];
  assert (count <= MULIB_EVDEV_READ_MAX);
  for (size_t i = 0; i < count; ++i)
    make_event (&events[i], EV_ABS, ABS_X, (int32_t)i);
  queue (events, count);
}

static mulib_evdev_sync_status
step (int fd, mulib_evdev_sync *sync, mulib_input_event_t *event,
      mulib_evdev_snapshot *snapshot)
{
  mulib_evdev_sync_status status = MULIB_EVDEV_SYNC_EMPTY;
  assert (mulib_evdev_sync_read (fd, sync, event, snapshot, &status)
          == MULIB_VFS_OK);
  return status;
}

static void
drop_report (void)
{
  mulib_evdev_native_event_ records[2];
  make_event (&records[0], EV_SYN, SYN_DROPPED, 0);
  make_event (&records[1], EV_SYN, SYN_REPORT, 0);
  queue (records, 2);
}

/* A drop written during a snapshot ioctl is detected, bounded, retried and
 * does not produce a mixed snapshot. */
static void
retry_during_snapshot (void)
{
  int fds[2];
  mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT;
  mulib_evdev_snapshot snapshot;
  mulib_input_event_t event;
  mulib_evdev_sync_status status;
  open_fixture (fds);
  drop_report ();
  inject_drops = 1;
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
  assert (sync.phase == 0 && sync.retries == 0 && !sync.stale);
  assert (snapshot.abs[ABS_X].value == 7);
  assert (sync.changed == 0);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_EMPTY);
  close_fixture (fds);
}

/* Every retry sees another concurrent drop: report UNSTABLE, keep state
 * retryable, and never publish the mixed snapshot. */
static void
retry_exhaustion (void)
{
  int fds[2];
  mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT;
  mulib_evdev_snapshot snapshot, old;
  mulib_input_event_t event;
  mulib_evdev_sync_status status;
  open_fixture (fds);
  drop_report ();
  inject_drops = MULIB_EVDEV_SYNC_RETRY_MAX;
  memset (&snapshot, 0xa5, sizeof snapshot);
  old = snapshot;
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_UNSTABLE);
  assert (sync.phase == 1 && sync.retries == 0 && !sync.stale);
  assert (!memcmp (&snapshot, &old, sizeof old));
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
  assert (sync.phase == 0 && sync.retries == 0);
  close_fixture (fds);
}

/* A generation change between two calls (across MORE) is not mixed into a
 * snapshot; the sync object stays poisoned until reinitialized. */
static void
identity_change_across_retry (void)
{
  int fds[2];
  mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT;
  mulib_evdev_snapshot snapshot, old;
  mulib_input_event_t event;
  mulib_evdev_sync_status status;
  open_fixture (fds);
  drop_report ();
  queue_busy (MULIB_EVDEV_READ_MAX);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_MORE && sync.phase == 2);
  assert (sync.have_identity);
  ++generation;
  memset (&snapshot, 0xa5, sizeof snapshot);
  old = snapshot;
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_STALE);
  assert (sync.stale && sync.phase == 0 && sync.retries == 0);
  assert (!memcmp (&snapshot, &old, sizeof old));
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_STALE);
  memset (&sync, 0, sizeof sync);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_EMPTY);
  close_fixture (fds);
}

/* The same detection applies when the identity changes during a retry window
 * in one call. */
static void
identity_change_during_retry (void)
{
  int fds[2];
  mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT;
  mulib_evdev_snapshot snapshot, old;
  mulib_input_event_t event;
  mulib_evdev_sync_status status;
  open_fixture (fds);
  drop_report ();
  inject_drops = 1;
  change_generation = 1;
  memset (&snapshot, 0xa5, sizeof snapshot);
  old = snapshot;
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_STALE);
  assert (sync.stale && sync.phase == 0);
  assert (!memcmp (&snapshot, &old, sizeof old));
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_STALE);
  close_fixture (fds);
}

/* Repeated drops and the MORE/WAITING boundary keep working. */
static void
repeated_drops (void)
{
  int fds[2];
  mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT;
  mulib_evdev_snapshot snapshot;
  mulib_input_event_t event;
  mulib_evdev_sync_status status;
  mulib_evdev_native_event_ report;
  open_fixture (fds);
  make_event (&report, EV_SYN, SYN_DROPPED, 0);
  queue (&report, 1);
  queue_busy (MULIB_EVDEV_READ_MAX);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_MORE && sync.phase == 1);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_WAITING && sync.phase == 1);
  make_event (&report, EV_SYN, SYN_REPORT, 0);
  queue (&report, 1);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
  close_fixture (fds);
}

/* One record below the budget completes; one record at the budget returns
 * MORE and resumes on the next call. */
static void
budget_boundaries (void)
{
  int fds[2];
  mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT;
  mulib_evdev_snapshot snapshot;
  mulib_input_event_t event;
  mulib_evdev_sync_status status;

  open_fixture (fds);
  drop_report ();
  queue_busy (MULIB_EVDEV_READ_MAX - 3);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
  close_fixture (fds);

  open_fixture (fds);
  memset (&sync, 0, sizeof sync);
  drop_report ();
  queue_busy (MULIB_EVDEV_READ_MAX - 2);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_MORE && sync.phase == 2);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
  close_fixture (fds);
}

/* A failed snapshot leaves all outputs and the recovery position intact, and
 * the next call drains and completes. */
static void
failed_snapshot_retryable (void)
{
  int fds[2];
  mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT;
  mulib_evdev_snapshot snapshot, old;
  mulib_input_event_t event, old_event;
  mulib_evdev_sync_status status, old_status;
  mulib_evdev_native_event_ abs;
  open_fixture (fds);
  drop_report ();
  fail_request = EVIOCGABS (ABS_X);
  memset (&snapshot, 0xa5, sizeof snapshot);
  old = snapshot;
  memset (&event, 0xa5, sizeof event);
  old_event = event;
  old_status = status = MULIB_EVDEV_SYNC_EVENT;
  assert (mulib_evdev_sync_read (fds[0], &sync, &event, &snapshot, &status)
          == MULIB_VFS_ENOTSUP);
  assert (sync.phase == 2 && sync.retries == 0);
  assert (!memcmp (&snapshot, &old, sizeof old));
  assert (!memcmp (&event, &old_event, sizeof old_event));
  assert (status == old_status);
  fail_request = 0;
  make_event (&abs, EV_ABS, ABS_X, 9);
  queue (&abs, 1);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
  assert (snapshot.abs[ABS_X].value == 7);
  close_fixture (fds);
}

/* Discarded key/axis codes are reported, relative motion is never tracked and
 * no synthetic event is delivered. */
static void
changes_and_no_synthetic_motion (void)
{
  int fds[2];
  mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT;
  mulib_evdev_snapshot snapshot;
  mulib_evdev_bits keys, axes;
  mulib_input_event_t event;
  mulib_evdev_sync_status status;
  mulib_evdev_native_event_ records[5];
  open_fixture (fds);
  memset (&keys, 0, sizeof keys);
  memset (&axes, 0, sizeof axes);
  assert (!mulib_evdev_sync_changes (&sync, &keys, &axes));
  make_event (&records[0], EV_SYN, SYN_DROPPED, 0);
  make_event (&records[1], EV_KEY, KEY_A, 1);
  make_event (&records[2], EV_ABS, ABS_X, 33);
  make_event (&records[3], EV_REL, REL_Y, 5);
  make_event (&records[4], EV_SYN, SYN_REPORT, 0);
  queue (records, 5);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
  assert (mulib_evdev_sync_changes (&sync, &keys, &axes));
  assert (mulib_evdev_has_bit (&keys, KEY_A));
  assert (mulib_evdev_has_bit (&axes, ABS_X));
  assert (!mulib_evdev_has_bit (&axes, ABS_Y));
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_EMPTY);
  make_event (&records[0], EV_KEY, KEY_B, 1);
  queue (records, 1);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_EVENT);
  assert (event.type == EV_KEY && event.code == KEY_B);
  close_fixture (fds);
}

/* An event that races the snapshot is held, not lost or reordered. */
static void
post_snapshot_event_is_held (void)
{
  int fds[2];
  mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT;
  mulib_evdev_snapshot snapshot;
  mulib_input_event_t event;
  mulib_evdev_sync_status status;
  open_fixture (fds);
  drop_report ();
  inject_keys = 1;
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_SNAPSHOT);
  assert (sync.pending);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_EVENT);
  assert (event.type == EV_KEY && event.code == KEY_B);
  status = step (fds[0], &sync, &event, &snapshot);
  assert (status == MULIB_EVDEV_SYNC_EMPTY);
  close_fixture (fds);
}

int
main (void)
{
  retry_during_snapshot ();
  retry_exhaustion ();
  identity_change_across_retry ();
  identity_change_during_retry ();
  repeated_drops ();
  budget_boundaries ();
  failed_snapshot_retryable ();
  changes_and_no_synthetic_motion ();
  post_snapshot_event_is_held ();
  return 0;
}
#else
int main (void) { return 0; }
#endif
