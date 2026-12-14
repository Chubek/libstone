Here is a **self-contained C program** using **`libevdev`** to read key events from an input device, and using **`/dev/uinput`** to send remapped events (e.g., remapping `KEY_F1` to `Ctrl+A`):

### Dependencies:

```sh
sudo apt install libevdev-dev
```

---

### Code:

```c
#include <libevdev/libevdev.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>

int emit(int fd, int type, int code, int val) {
struct input_event ev = {
.type = type, .code = code, .value = val
};
gettimeofday(&ev.time, NULL);
if (write(fd, &ev, sizeof(ev)) < 0) return -1;
return 0;
}

int emit_key_combo(int fd, int down) {
// down = 1 for keydown, 0 for keyup
emit(fd, EV_KEY, KEY_LEFTCTRL, down);
emit(fd, EV_KEY, KEY_A, down);
emit(fd, EV_SYN, SYN_REPORT, 0);
return 0;
}

int setup_uinput() {
int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
if (fd < 0) return -1;

ioctl(fd, UI_SET_EVBIT, EV_KEY);
ioctl(fd, UI_SET_KEYBIT, KEY_LEFTCTRL);
ioctl(fd, UI_SET_KEYBIT, KEY_A);

struct uinput_user_dev uidev = {0};
snprintf(uidev.name, UINPUT_MAX_NAME_SIZE, "macro-uinput");
uidev.id.bustype = BUS_USB;
uidev.id.vendor = 0x1;
uidev.id.product = 0x1;

write(fd, &uidev, sizeof(uidev));
ioctl(fd, UI_DEV_CREATE);
sleep(1); // let device settle
return fd;
}

int main() {
const char *devpath = "/dev/input/event6"; // replace with correct one

int fd = open(devpath, O_RDONLY|O_NONBLOCK);
if (fd < 0) { perror("open"); return 1; }

struct libevdev *dev = NULL;
if (libevdev_new_from_fd(fd, &dev) < 0) {
fprintf(stderr, "libevdev init failed\n");
return 1;
}

int outfd = setup_uinput();
if (outfd < 0) { perror("uinput"); return 1; }

struct input_event ev;
while (1) {
int rc = libevdev_next_event(dev, LIBEVDEV_READ_FLAG_NORMAL, &ev);
if (rc == 0 && ev.type == EV_KEY && ev.code == KEY_F1) {
emit_key_combo(outfd, ev.value);  // press or release
}
usleep(5000);
}

ioctl(outfd, UI_DEV_DESTROY);
close(outfd);
libevdev_free(dev);
close(fd);
return 0;
}
```

---

This program:

* Reads from a macro device (`/dev/input/event6` or `/dev/input/by-id/...`)
* When `F1` is pressed, it emits `Ctrl+A`
* Uses `libevdev` to read, and raw `/dev/uinput` to emit

Let me know if you'd like a `libudev`-based device lookup too.
