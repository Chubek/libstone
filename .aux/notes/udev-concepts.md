Here’s a breakdown of each `udev`-related concept, based on authoritative sources:

---

### ⚙️ `action`

* Represents the kernel/u‑event action being processed: common values are `"add"`, `"remove"`, `"change"` etc.
(Used in rules like `ACTION=="add"` to match device events) ([downtowndougbrown.com][1]).

---

### 🔗 `devlinks`

* Contains all symlinks created for this device under `/dev`, such as `/dev/input/by-id/...`. Useful for identifying devices via alias names.
(It's the list you see under the `DEVLINKS` property exposed by libudev.)

---

### 📁 `devnode`

* The actual device node file, e.g., `/dev/input/event6`. You retrieve this with `udev_device_get_devnode()` to open the device.

---

### 🔢 `devnum`

* Contains the device’s kernel-assigned number (major:minor) via sysfs (`dev` attribute). Useful for uniquely identifying block or char devices ([wiki.archlinux.org][2], [github.com][3], [downtowndougbrown.com][1]).

---

### 🌐 `devpath`

* The full sysfs path under `/sys`, describing the device’s location in the device tree (e.g., `/class/net/eth0` or `/devices/...`).
  Shows up in `udevadm info` as `DEVPATH` ([manpages.ubuntu.com][4]).

---

### 🔧 `devtype`

* The type within a subsystem, e.g., `"partition"` for block devices, `"usb_interface"`, etc. Can help differentiate roles or parts of composite devices.

---

### 🧩 `driver`

* Name of the kernel driver bound to this device, as shown by `DRIVER` or obtained via `udev_device_get_driver()`.
  (Libudev returns the driver name or `NULL` if none is bound) ([askubuntu.com][5], [github.com][3]).

---

### 🔝 `parent`

* Refers to the parent device in sysfs’s hierarchical structure—for example, a USB interface might be a parent of a HID interface.
  (Used in attribute traversal via `udev_device_get_parent()` and sysfs rule matching)

---

### 🏷️ `property`

* Represents environment variables set by udev rules or the kernel, like `ID_VENDOR`, `ID_MODEL`, `ID_INPUT_KEYBOARD`, etc. Accessible via `udev_device_get_property_value()` .

---

### 🔌 `subsystem`

* Kernel-defined class grouping devices of the same kind—e.g. `"usb"`, `"block"`, `"input"`, `"tty"`. Drives behavior in enumeration and rules .

---

### 🗄️ `sysattr`

* Sysfs attribute under `/sys/...`, such as `idVendor`, `idProduct`, or `serial`. Exposed in udev rules via `ATTR{...}`.

---

### 🏷️ `sysname`

* Kernel’s base name for the device (KERNEL), e.g., `"sd"`, `"ttyUSB0"`, `"event6"`. Use `udev_enumerate_add_match_sysname()` to match by this.

---

### 🌳 `syspath`

* Internal identifier used by libudev to refer to the sysfs device path—the same string you pass to `udev_device_new_from_syspath()`.

---

### 🏷️ `tag`

* A marker assigned in udev rules using `TAG+="something"`, allowing later matching in libudev or more rules (via `add_match_tag()`).

---

### 🧾 Quick Reference Table

| Term          | Description                                     |
| ------------- | ----------------------------------------------- |
| **action**    | u‑event operation: add/remove/change            |
| **devlinks**  | Symlinks under `/dev` for easier identification |
| **devnode**   | Actual device file (e.g. `/dev/event6`)         |
| **devnum**    | Device’s `major:minor` number                   |
| **devpath**   | Sysfs path (e.g. `/sys/class/...`)              |
| **devtype**   | Role type within its subsystem                  |
| **driver**    | Kernel driver bound to this device              |
| **parent**    | Sysfs parent device                             |
| **property**  | Environment variables like `ID_*`               |
| **subsystem** | Kernel group/category (e.g. `usb`, `input`)     |
| **sysattr**   | Sysfs attribute (e.g. `ATTR{idVendor}`)         |
| **sysname**   | Kernel-assigned name (KERNEL)                   |
| **syspath**   | Internal libudev sysfs path                     |
| **tag**       | Custom string marker assigned in rules          |

---

These form the core metadata model in **libudev** and **udev rule matching**, and are crucial for device filtering, enumeration, and programmatic opening. Let me know if you want examples of using any specific one in C or rules!

[1]: https://www.downtowndougbrown.com/2014/03/linux-udev-rules/?utm_source=chatgpt.com "Linux udev rules - Downtown Doug Brown"
[2]: https://wiki.archlinux.org/title/Udev?utm_source=chatgpt.com "udev - ArchWiki"
[3]: https://github.com/pavlinux/udev/blob/master/src/libudev-device.c?utm_source=chatgpt.com "udev/src/libudev-device.c at master · pavlinux/udev - GitHub"
[4]: https://manpages.ubuntu.com/manpages/noble/man8/udevadm.8.html?utm_source=chatgpt.com "udevadm - udev management tool - Ubuntu Manpage"
[5]: https://askubuntu.com/questions/698990/distinguishing-between-two-similar-usb-devices?utm_source=chatgpt.com "Distinguishing between two similar usb devices - Ask Ubuntu"
