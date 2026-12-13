#include <stdio.h>
#define MULIB_IMPL_VFS
#define MULIB_IMPL_DEVFS
#define MULIB_IMPL_SYSFS
#define MULIB_IMPL_EVDEV
#include "mulib-evdev.h"

#ifdef __linux__
#include <errno.h>
#include <poll.h>
#include <unistd.h>

static unsigned
count_bits (const mulib_evdev_bits *bits)
{
  unsigned total = 0;
  for (size_t i = 0; i < sizeof bits->bytes; ++i)
    {
      unsigned byte = bits->bytes[i];
      while (byte)
        {
          total += byte & 1u;
          byte >>= 1;
        }
    }
  return total;
}
#endif

int
main (int argc, char **argv)
{
  if (argc != 2)
    {
      fprintf (stderr, "usage: %s input/eventN\n", argv[0]);
      return argc == 1 ? 0 : 2;
    }
#ifdef __linux__
  mulib_devfs dev;
  mulib_sysfs sys;
  mulib_evdev_info info;
  mulib_input_event_t event;
  mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT;
  mulib_evdev_snapshot snapshot;
  mulib_evdev_sync_status state;
  char name[256], path[MULIB_VFS_PATH_CAP];
  struct pollfd ready;
  int fd, status;
  mulib_vfs_result r = mulib_devfs_init (&dev, NULL);
  if (!r)
    r = mulib_evdev_open (&dev, argv[1], &fd);
  if (r)
    {
      fprintf (stderr, "evdev open: %d\n", (int)r);
      return 1;
    }

  if (mulib_evdev_get_string (fd, MULIB_EVDEV_NAME, name, sizeof (name)) == 0)
    printf ("Device: %s\n", name);
  if (mulib_evdev_get_info (fd, &info) == 0)
    printf ("Vendor: %04x  Product: %04x\n", (unsigned)info.vendor,
            (unsigned)info.product);
  if (mulib_sysfs_init (&sys, NULL, "/sys", 256) == 0
      && mulib_evdev_sysfs_path (&sys, fd, path, sizeof (path)) == 0)
    printf ("Sysfs: %s\n", path);

  ready.fd = fd;
  ready.events = POLLIN;
  do
    status = poll (&ready, 1, 1000);
  while (status < 0 && errno == EINTR);
  if (status < 0)
    r = MULIB_VFS_EIO;
  else if (status == 0)
    puts ("No events");
  else
    {
      do
        {
          r = mulib_evdev_sync_read (fd, &sync, &event, &snapshot, &state);
          if (r)
            break;
          if (state == MULIB_EVDEV_SYNC_EVENT)
            printf ("event %u:%u = %d\n", event.type, event.code, event.value);
          else if (state == MULIB_EVDEV_SYNC_SNAPSHOT)
            {
              mulib_evdev_bits keys, axes;
              unsigned changed
                  = mulib_evdev_sync_changes (&sync, &keys, &axes);
              printf ("Dropped events: replace tracked state (%zu MT slots, "
                      "%u key and %u axis codes changed)\n",
                      snapshot.slot_count, changed ? count_bits (&keys) : 0,
                      changed ? count_bits (&axes) : 0);
            }
          else if (state == MULIB_EVDEV_SYNC_STALE)
            {
              fputs ("Device identity changed during recovery; reopen\n",
                     stderr);
              break;
            }
          else if (state == MULIB_EVDEV_SYNC_UNSTABLE)
            {
              fputs ("Recovery snapshot unstable; retry or reopen\n", stderr);
              break;
            }
        }
      while (state != MULIB_EVDEV_SYNC_EMPTY
             && (state != MULIB_EVDEV_SYNC_WAITING || sync.phase == 2));
    }
  (void)close (fd);
  if (r)
    fprintf (stderr, "evdev read: %d\n", (int)r);
  return r != MULIB_VFS_OK;
#else
  fputs ("Native evdev requires Linux\n", stderr);
  return 1;
#endif
}
