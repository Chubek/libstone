To do this **without external libraries**, the most straightforward method is to use Linux’s built‑in **uinput** kernel module from **userspace**. Here’s how you can:

---

## ✅ 1. Use uinput in userspace

### a) Enable and open uinput

1. Make sure the module is loaded:

```bash
sudo modprobe uinput
ls -l /dev/uinput  # or /dev/input/uinput
```

2. Open `/dev/uinput`:

```c
int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
```

### b) Set device capabilities (enable F13):

```c
ioctl(fd, UI_SET_EVBIT, EV_KEY);
ioctl(fd, UI_SET_KEYBIT, KEY_F13);
```

*If you want more keys (F14–F24), declare each KEY\_F14, KEY\_F15, etc.*

### c) Configure and create the device:

```c
struct uinput_setup usetup;
memset(&usetup, 0, sizeof(usetup));
usetup.id.bustype = BUS_USB;
usetup.id.vendor  = 0x1234;
usetup.id.product = 0x5678;
strcpy(usetup.name, "Virtual Keyboard Device");
ioctl(fd, UI_DEV_SETUP, &usetup);
ioctl(fd, UI_DEV_CREATE);
sleep(1);  // let userspace recognize it
```

### d) Emit a key event (press + release):

```c
void emit(int fd, int type, int code, int val) {
struct input_event ie = { .time = {0}, .type = type, .code = code, .value = val };
write(fd, &ie, sizeof(ie));
}

emit(fd, EV_KEY, KEY_F13, 1);
emit(fd, EV_SYN, SYN_REPORT, 0);
emit(fd, EV_KEY, KEY_F13, 0);
emit(fd, EV_SYN, SYN_REPORT, 0);
```

Finally clean up:

```c
sleep(1);
ioctl(fd, UI_DEV_DESTROY);
close(fd);
```

This is based on the official Linux kernel uinput docs ([kernel.org][1]).

---

## 🛠 2. Alternative: Kernel‑space virtual driver

If you want maximum control **without userspace**, you can write a tiny **kernel module** that:

* calls `input_allocate_device()`
* sets event bits for EV\_KEY and KEY\_F13+
* registers via `input_register_device()`
* within your own logic, invokes `input_report_key(dev, KEY_F13, 1)` and `input_sync(dev)` etc.

The kernel docs have a minimal button-driver example that covers the pattern ([kernel.org][2]).

---

## 💡 Tips & gotchas

* You **must** have WRITE permission on `/dev/uinput` (run as root or via udev group).
* Use `evtest` to observe that your virtual device exists and KEY\_F13 is recognized ([stackoverflow.com][3]).
* In X11 environments, desktops will often honor F13–F24 automatically if the keycodes are emitted by an input device.
* If you only need to simulate GUI keypresses and *don’t mind libraries*, tools like `xdotool`, `xte`, or language wrappers exist—but they are layered on top of mechanisms like uinput ([discussions.unity.com][4], [unix.stackexchange.com][5]).

---

## ✅ Summary

* **Userspace (uinput)** is easiest: open `/dev/uinput`, ioctl to enable, emit EV\_KEY F13, sync, destroy.
* **Kernel module** gives lower-level control: define an input device and report keys via `input_report_key`.
* Ensure permissions and test with `evtest`.

Let me know if you want a full compiled C example or support for multiple keys/events!

[1]: https://www.kernel.org/doc/html/v4.16/input/uinput.html?utm_source=chatgpt.com "7. uinput module — The Linux Kernel documentation"
[2]: https://www.kernel.org/doc/html/v5.4/input/input-programming.html?utm_source=chatgpt.com "1. Creating an input device driver - The Linux Kernel Archives"
[3]: https://stackoverflow.com/questions/44754645/using-c-to-simulate-a-keystroke-in-linux-with-the-uinput-library?utm_source=chatgpt.com "Using C to simulate a keystroke in linux with the uinput library"
[4]: https://discussions.unity.com/t/new-input-system-does-not-seem-to-respond-to-f13-keys/842223?utm_source=chatgpt.com "new Input System does not seem to respond to F13+ keys"
[5]: https://unix.stackexchange.com/questions/267704/command-to-simulate-keyboard-input?utm_source=chatgpt.com "Command to simulate keyboard input - Unix & Linux Stack Exchange"
