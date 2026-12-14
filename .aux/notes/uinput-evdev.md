You can emulate input events via **libevdev + uinput**, using a virtual input device. Here's a clean workflow using C:

---

## 📦 1. Create a source `libevdev` device

You can base it on an existing real device or build a fresh one.

**From existing device:**

```c
int fd_src = open("/dev/input/event6", O_RDONLY | O_NONBLOCK);
struct libevdev *src;
int rc = libevdev_new_from_fd(fd_src, &src);
if (rc < 0) /* handle error */;
```

**Or from scratch:**

```c
struct libevdev *src = libevdev_new();
libevdev_set_name(src, "my virtual keyboard");
libevdev_enable_event_type(src, EV_KEY);
libevdev_enable_event_code(src, EV_KEY, KEY_A, NULL);
// Add other keys/types as needed
```

([freedesktop.org][1])

---

## ⚙️ 2. Instantiate a `uinput` device

```c
struct libevdev_uinput *uidev;
int rc = libevdev_uinput_create_from_device(src, LIBEVDEV_UINPUT_OPEN_MANAGED, &uidev);
if (rc < 0) /* error */;
```

This automatically opens `/dev/uinput` and registers your virtual device. ([sources.debian.org][2])

---

## 📝 3. Write events

Use `libevdev_uinput_write_event` to send input:

```c
libevdev_uinput_write_event(uidev, EV_KEY, KEY_A, 1);   // press A
libevdev_uinput_write_event(uidev, EV_SYN, SYN_REPORT, 0);
libevdev_uinput_write_event(uidev, EV_KEY, KEY_A, 0);   // release A
libevdev_uinput_write_event(uidev, EV_SYN, SYN_REPORT, 0);
```

Always follow each event batch with `EV_SYN/SYN_REPORT`. ([freedesktop.org][1])

---

## 🧹 4. Cleanup

```c
libevdev_uinput_destroy(uidev);
// If you opened /dev/uinput manually, close it. With managed mode, it's handled.
libevdev_free(src);
close(fd_src); // if applicable
```



---

### ✅ Full Minimal Example

```c
#include <fcntl.h>
#include <libevdev/libevdev.h>
#include <libevdev/libevdev-uinput.h>

int main(){
:contentReference[oaicite:9]{index=9}
:contentReference[oaicite:10]{index=10}
:contentReference[oaicite:11]{index=11}
:contentReference[oaicite:12]{index=12}

struct libevdev_uinput *uidev;
int rc = libevdev_uinput_create_from_device(
dev, LIBEVDEV_UINPUT_OPEN_MANAGED, &uidev);
if (rc) return rc;

libevdev_uinput_write_event(uidev, EV_KEY, KEY_A, 1);
libevdev_uinput_write_event(uidev, EV_SYN, SYN_REPORT, 0);
libevdev_uinput_write_event(uidev, EV_KEY, KEY_A, 0);
libevdev_uinput_write_event(uidev, EV_SYN, SYN_REPORT, 0);

libevdev_uinput_destroy(uidev);
libevdev_free(dev);
return 0;
}
```

---

### 🧠 Tips

* Ensure your process has permission to write to `/dev/uinput`.
* Add a small delay (e.g., `sleep(1)`) after creation so the system registers the new device before sending events. Otherwise, input daemons like X or Wayland might miss them. ([stackoverflow.com][3])
* If reusing an existing device, ensure you've enabled only the event codes it supports.

---

Let me know if you want help integrating this into a hotkey manager or replicating events from a real device!

[1]: https://www.freedesktop.org/software/libevdev/doc/latest/group__uinput.html?utm_source=chatgpt.com "libevdev: uinput device creation - Freedesktop.org"
[2]: https://sources.debian.org/src/libevdev/1.13.0%2Bdfsg-1/libevdev/libevdev-uinput.h/?utm_source=chatgpt.com "File: libevdev-uinput.h - Debian Sources"
[3]: https://stackoverflow.com/questions/23092855/how-to-generate-keyboard-input-using-libevdev-in-c?utm_source=chatgpt.com "How to Generate Keyboard Input Using libevdev in C - Stack Overflow"
