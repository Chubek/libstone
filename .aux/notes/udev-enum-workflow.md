Here’s a step-by-step breakdown of the typical **libudev** workflow to retrieve a device’s **devnode** (e.g., `/dev/input/event6`):

---

### 🔍 1. Create a udev context

```c
struct udev *udev = udev_new();
```

Initializes the library and opens the netlink connection internally. ([ftp.ntu.edu.tw][1], [gnuinos.org][2])

---

### ⚙️ 2. Build an enumeration

```c
struct udev_enumerate *e = udev_enumerate_new(udev);
udev_enumerate_add_match_subsystem(e, "input");
udev_enumerate_scan_devices(e);
```

Searches through `/sys` for devices—here filtering to the "input" subsystem.&#x20;

---

### 📝 3. Fetch devices found

```c
udev_list_entry_foreach(it, udev_enumerate_get_list_entry(e)) {
const char *syspath = udev_list_entry_get_name(it);
// syspath is something like "/sys/devices/.../event6"
}
```

---

### 📦 4. Create udev\_device from syspath

```c
struct udev_device *dev = udev_device_new_from_syspath(udev, syspath);
```

This loads all sysfs and udev metadata into memory. ([tanstaafl.co.uk][3])

---

### 📂 5. Retrieve properties

* **`udev_device_get_devnode(dev)`**: gives the `/dev/...` device node path—triggering metadata load if needed. ([kernel.googlesource.com][4])
* Other getters:

* `udev_device_get_subsystem(dev)` → e.g., `"input"` ([github.com][5])
* `udev_device_get_devpath(dev)` → sysfs devpath
* `udev_device_get_devnum(dev)` → major:minor numbers
* `udev_device_get_driver(dev)` → driver name, if bound

---

### 🧹 6. Clean up

```c
udev_device_unref(dev);
...
udev_enumerate_unref(e);
udev_unref(udev);
```

Releases all allocated memory and closes the netlink connection. ([freedesktop.org][6], [gnuinos.org][2])

---

### 🧠 Why it’s this way

* **`sysfs → enumeration → udev_device → devnode`**
You query the kernel’s device tree via sysfs, then turn that into a fully‑loaded `udev_device`, from which you can extract properties like the actual device node path.

* **Lazy loading**
Methods like `udev_device_get_devnode()` may trigger additional loads (e.g. processing `uevent` data) when first called. ([kernel.googlesource.com][4])

---

### ✅ Summary

1. **Initialize** context with `udev_new()`.
2. **Enumerate** devices via sysfs.
3. **Create** a `udev_device` for each match.
4. **Call** `udev_device_get_devnode()` to get the `/dev/...` node.
5. **Cleanup** to free resources.

Let me know if you'd like code showcasing filtering by specific properties or integrating this into an event loop!

[1]: https://ftp.ntu.edu.tw/linux/utils/kernel/hotplug/libudev/libudev-udev-device.html?utm_source=chatgpt.com "udev_device"
[2]: https://www.gnuinos.org/libudev-compat/?utm_source=chatgpt.com "libudev-compat's ABI-compatibility - Gnuinos"
[3]: https://www.tanstaafl.co.uk/2014/10/libudev-to-the-rescue/?utm_source=chatgpt.com "libudev to the rescue! | www.tanstaafl.co.uk"
[4]: https://kernel.googlesource.com/pub/scm/linux/hotplug/udev/%2B/refs/tags/176/src/libudev-device.c?utm_source=chatgpt.com "src/libudev-device.c - pub/scm/linux/hotplug/udev - Git at Google"
[5]: https://github.com/lcp/misc/blob/master/libudev/platform-input.c?utm_source=chatgpt.com "misc/libudev/platform-input.c at master - GitHub"
[6]: https://www.freedesktop.org/software/systemd/coverage/libudev/libudev-device.c.gcov.html?utm_source=chatgpt.com "LCOV - systemd test coverage - libudev/libudev-device.c"
