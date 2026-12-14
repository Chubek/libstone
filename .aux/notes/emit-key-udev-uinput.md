Here is a **self-contained C program** that:

* Reads keyboard events from a specific `/dev/input/eventX`
* Remaps `F13` to a `Ctrl+A` press
* Sends the modified key combo using a virtual keyboard via `/dev/uinput`

---

### ✅ Full Program

```c
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <sys/ioctl.h>

void setup_uinput_device(int uinput_fd) {
// Enable key events and specific keys
ioctl(uinput_fd, UI_SET_EVBIT, EV_KEY);
ioctl(uinput_fd, UI_SET_KEYBIT, KEY_LEFTCTRL);
ioctl(uinput_fd, UI_SET_KEYBIT, KEY_A);

struct uinput_user_dev uidev = {0};
snprintf(uidev.name, UINPUT_MAX_NAME_SIZE, "macro-virtual-keyboard");
uidev.id.bustype = BUS_USB;
uidev.id.vendor  = 0x1234;
uidev.id.product = 0x5678;
uidev.id.version = 1;

write(uinput_fd, &uidev, sizeof(uidev));
if (ioctl(uinput_fd, UI_DEV_CREATE) < 0) {
perror("UI_DEV_CREATE");
exit(1);
}

sleep(1); // Wait for device to be fully registered
}

void emit_key(int fd, int code, int value) {
struct input_event ev = {
.type = EV_KEY,
.code = code,
.value = value,
.time = {0, 0}
};
write(fd, &ev, sizeof(ev));

struct input_event syn = {
.type = EV_SYN,
.code = SYN_REPORT,
.value = 0,
.time = {0, 0}
};
write(fd, &syn, sizeof(syn));
}

int main(int argc, char *argv[]) {
if (argc != 2) {
fprintf(stderr, "Usage: %s /dev/input/eventX\n", argv[0]);
return 1;
}

const char *input_path = argv[1];

int input_fd = open(input_path, O_RDONLY);
if (input_fd < 0) {
perror("open input device");
return 1;
}

int uinput_fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
if (uinput_fd < 0) {
perror("open /dev/uinput");
return 1;
}

setup_uinput_device(uinput_fd);

struct input_event ev;
while (read(input_fd, &ev, sizeof(ev)) == sizeof(ev)) {
if (ev.type == EV_KEY && ev.code == KEY_F13) {
if (ev.value == 1) { // key down
emit_key(uinput_fd, KEY_LEFTCTRL, 1);
emit_key(uinput_fd, KEY_A, 1);
} else if (ev.value == 0) { // key up
emit_key(uinput_fd, KEY_A, 0);
emit_key(uinput_fd, KEY_LEFTCTRL, 0);
}
}
}

ioctl(uinput_fd, UI_DEV_DESTROY);
close(uinput_fd);
close(input_fd);
return 0;
}
```

---

### 🔧 Compile & Run

```bash
gcc -o remapper remapper.c
sudo ./remapper /dev/input/event6  # or any other keyboard device
```

---

### 🔐 Permissions

Ensure your user can:

* Read from `/dev/input/eventX`
* Write to `/dev/uinput`

Or run with `sudo`.

---

Let me know if you want to target more keys, toggle states, or support multiple key combos.
