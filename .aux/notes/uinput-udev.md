To remap keyboard input entirely in C, you must:

1. Open the **input event device** (e.g., `/dev/input/event6`).
2. Read `struct input_event` events from it.
3. Modify the events (your custom logic).
4. Send the modified events using **`/dev/uinput`**.

---

### ✅ Minimal working pipeline in C

#### 1. Read events

```c
#include <stdio.h>
#include <stdlib.h>
#include <linux/input.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

int main(void)
{
const char *input_dev = getenv("REMAP_EVENT_X_NUM"); // e.g., "/dev/input/event6"
int fd_in = open(input_dev, O_RDONLY);
if (fd_in < 0) { perror("open input"); return 1; }

struct input_event ev;

while (read(fd_in, &ev, sizeof(ev)) == sizeof(ev)) {
if (ev.type == EV_KEY && ev.code == KEY_F13) {
// Remap F13 to Ctrl+A
struct input_event remap[4] = {
{ .type = EV_KEY, .code = KEY_LEFTCTRL, .value = 1 },
{ .type = EV_KEY, .code = KEY_A, .value = 1 },
{ .type = EV_KEY, .code = KEY_A, .value = 0 },
{ .type = EV_KEY, .code = KEY_LEFTCTRL, .value = 0 },
};
int fd_out = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
if (fd_out < 0) { perror("open uinput"); exit(1); }

// setup (minimal) and emit
// omitted here: see uinput setup below

close(fd_out);
}
}

close(fd_in);
return 0;
}
```

---

### ✅ uinput device setup

You need to:

1. Open `/dev/uinput`
2. Use `ioctl()` to configure the virtual device
3. Write `struct input_event`s to send keys

Here's a **minimal uinput setup** function (before writing events):

```c
#include <linux/uinput.h>

void setup_uinput(int fd) {
    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_KEYBIT, KEY_LEFTCTRL);
    ioctl(fd, UI_SET_KEYBIT, KEY_A);

    struct uinput_user_dev uidev = {0};
    snprintf(uidev.name, UINPUT_MAX_NAME_SIZE, "macro-kb");
    uidev.id.bustype = BUS_USB;
    uidev.id.vendor  = 0x1234;
    uidev.id.product = 0x5678;
    uidev.id.version = 1;

    write(fd, &uidev, sizeof(uidev));
    ioctl(fd, UI_DEV_CREATE);
    sleep(1); // wait for /dev/input/eventX to appear
}
```

Call this once after opening `/dev/uinput`.

Then use `write(fd, &ev, sizeof(ev))` to send keypresses.

---

### ✅ Notes

* **Permissions**: Run as root or set proper udev permissions for `/dev/input/eventX` and `/dev/uinput`.
* **Nonblocking behavior**: Don't open both input and uinput as non-blocking unless needed.
* **udevmon alternative**: This approach replaces `interception-tools` — it gives you total control in C.

---

Would you like a **complete self-contained C program** that remaps F13 to Ctrl+A, using `/dev/input/eventX` and `/dev/uinput`?
