### **Coupling `libudev` with `libevdev` for Input Device Handling**

`libudev` and `libevdev` serve different but complementary roles in Linux device handling:
- **`libudev`** → Monitors and enumerates devices (e.g., detecting when a keyboard/mouse is plugged in).
- **`libevdev`** → Reads and processes input events (e.g., key presses, mouse movements).

To combine them, follow this workflow:

---

## **1. Use `libudev` to Detect Input Devices**
First, set up a `udev_monitor` to watch for input devices (e.g., keyboards, mice) in the `input` subsystem.

### **Example: Monitoring Input Devices**
```c
#include <libudev.h>
#include <stdio.h>
#include <poll.h>

int main() {
struct udev *udev = udev_new();
struct udev_monitor *mon = udev_monitor_new_from_netlink(udev, "udev");

// Filter for input devices (keyboards, mice, etc.)
udev_monitor_filter_add_match_subsystem_devtype(mon, "input", NULL);
udev_monitor_enable_receiving(mon);

int fd = udev_monitor_get_fd(mon);
struct pollfd pfd = { .fd = fd, .events = POLLIN };

while (1) {
poll(&pfd, 1, -1); // Wait for events

struct udev_device *dev = udev_monitor_receive_device(mon);
if (!dev) continue;

const char *action = udev_device_get_action(dev);
const char *devnode = udev_device_get_devnode(dev); // e.g., /dev/input/event3

if (devnode && strcmp(action, "add") == 0) {
printf("New input device: %s\n", devnode);
// Here, we'd pass `devnode` to libevdev
        }

        udev_device_unref(dev);
    }

    udev_monitor_unref(mon);
    udev_unref(udev);
    return 0;
}
```

---

## **2. Use `libevdev` to Read Input Events**
Once `libudev` detects a new input device (`/dev/input/eventX`), use `libevdev` to read events from it.

### **Example: Reading Events with `libevdev`**
```c
#include <libevdev/libevdev.h>
#include <fcntl.h>
#include <unistd.h>

void handle_events(const char *devnode) {
    int fd = open(devnode, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        perror("Failed to open device");
        return;
    }

    struct libevdev *dev = NULL;
    int rc = libevdev_new_from_fd(fd, &dev);
    if (rc < 0) {
        fprintf(stderr, "Failed to init libevdev (%s)\n", strerror(-rc));
        close(fd);
        return;
    }

    printf("Input device: %s\n", libevdev_get_name(dev));

    while (1) {
        struct input_event ev;
        rc = libevdev_next_event(dev, LIBEVDEV_READ_FLAG_NORMAL, &ev);
        if (rc == LIBEVDEV_READ_STATUS_SUCCESS) {
            printf("Event: type=%d code=%d value=%d\n", ev.type, ev.code, ev.value);
        } else if (rc == -EAGAIN) {
            // No events available (non-blocking mode)
            usleep(10000); // Sleep 10ms to avoid busy-waiting
        } else {
            break; // Error or device disconnected
        }
    }

    libevdev_free(dev);
    close(fd);
}
```

---

## **3. Combining Both Libraries**
Modify the `libudev` example to call `handle_events()` when a new input device appears:

```c
if (devnode && strcmp(action, "add") == 0) {
    printf("New input device: %s\n", devnode);
    handle_events(devnode); // Start reading events with libevdev
}
```

---

## **Key Integration Points**
| **Step** | **Library** | **Purpose** |
|----------|------------|------------|
| **Device detection** | `libudev` | Monitors `/dev/input/event*` for new devices. |
| **Event handling** | `libevdev` | Reads input events (keys, mouse movements). |
| **Device node** | `libudev` → `libevdev` | Passes `/dev/input/eventX` from `udev` to `evdev`. |
| **Error handling** | Both | Check `fd` validity, `EAGAIN` for non-blocking reads. |

---

## **Full Example: `libudev` + `libevdev`**
```c
#include <libudev.h>
#include <libevdev/libevdev.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <stdio.h>

void handle_events(const char *devnode) {
    int fd = open(devnode, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return;

    struct libevdev *dev = NULL;
    if (libevdev_new_from_fd(fd, &dev) < 0) {
        close(fd);
        return;
    }

    printf("Listening to: %s\n", libevdev_get_name(dev));

    while (1) {
        struct input_event ev;
        int rc = libevdev_next_event(dev, LIBEVDEV_READ_FLAG_NORMAL, &ev);
        if (rc == LIBEVDEV_READ_STATUS_SUCCESS) {
            printf("Event: type=%d code=%d value=%d\n", ev.type, ev.code, ev.value);
        } else if (rc != -EAGAIN) {
            break; // Error or device removed
        }
        usleep(10000);
    }

    libevdev_free(dev);
    close(fd);
}

int main() {
    struct udev *udev = udev_new();
    struct udev_monitor *mon = udev_monitor_new_from_netlink(udev, "udev");
    udev_monitor_filter_add_match_subsystem_devtype(mon, "input", NULL);
    udev_monitor_enable_receiving(mon);

    struct pollfd pfd = { .fd = udev_monitor_get_fd(mon), .events = POLLIN };

    while (1) {
        poll(&pfd, 1, -1);
        struct udev_device *dev = udev_monitor_receive_device(mon);
        if (!dev) continue;

        const char *action = udev_device_get_action(dev);
        const char *devnode = udev_device_get_devnode(dev);

        if (devnode && strcmp(action, "add") == 0) {
            handle_events(devnode); // Forward to libevdev
        }

        udev_device_unref(dev);
    }

    udev_monitor_unref(mon);
    udev_unref(udev);
    return 0;
}
```

---

## **Key Takeaways**
1. **`libudev` detects devices** → Watches `/dev/input/event*` for new input devices.
2. **`libevdev` processes events** → Reads `input_event` structs from the device.
3. **Combine them**:
   - Use `udev_monitor` to get `devnode` (e.g., `/dev/input/event3`).
   - Pass `devnode` to `libevdev_new_from_fd()`.
   - Loop over events with `libevdev_next_event()`.

This approach is used in **game controllers**, **keyboard/mouse input handlers**, and **custom input daemons**. Let me know if you need further optimizations!