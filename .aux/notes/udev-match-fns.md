Here's what each term refers to in the context of `udev_enumerate_add_match_*` functions:

---

### 🧩 1. `subsystem`

A **subsystem** groups devices under a common kernel class (e.g., `"usb"`, `"block"`, `"input"`). Matching by subsystem filters enumeration to devices in that kernel subsystem ([ftp.ntu.edu.tw][1], [github.com][2]).

---

### ⚙️ 2. `sysattr`

A **sysattr** is an attribute under the `/sys` filesystem for that device (e.g., `"idVendor"`, `"idProduct"`, `"model"`). You can match a sysattr name and optionally its value to include or exclude devices based on that attribute .

---

### 🏷️ 3. `sysname`

The **sysname** (or `kernel name`) is the raw name the kernel uses for the device in `/sys` (e.g., `"event6"`, `"sda"`). Matching this lets you filter by the kernel-assigned name .

---

### 🔖 4. `tag`

A **tag** is an extra property string constructed by udev rules (e.g., adding `"udev-tag"`). Matching by tag allows filtering devices that have been marked with a specific udev tag ([ftp.ntu.edu.tw][1]).

---

### ✅ 5. `udev_enumerate_add_match_is_initialized`

This function filters only devices that have been **fully initialized** by udev:

> “Match only devices which udev has set up already. This makes sure that the device node permissions and context are properly set and that network devices are fully renamed.” ([ftp.ntu.edu.tw][1])

Use this to avoid selecting devices that are still being processed and aren't ready for use.

---

### 🧾 Summary Table

| Match Function                          | Filters by...                               |
| --------------------------------------- | ------------------------------------------- |
| `add_match_subsystem("input")`          | Kernel subsystem (e.g., "input")            |
| `add_match_sysattr("idVendor", "046d")` | Sysfs attribute/value                       |
| `add_match_sysname("event6")`           | Kernel-assigned name                        |
| `add_match_tag("my-tag")`               | udev tag added by rules                     |
| `add_match_is_initialized()`            | Devices that are fully processed and usable |

---

Use these functions to precisely narrow down which device entries are enumerated before opening them. Let me know if you'd like detailed code examples using any of these!

[1]: https://ftp.ntu.edu.tw/linux/utils/kernel/hotplug/libudev/libudev-udev-enumerate.html?utm_source=chatgpt.com "udev_enumerate"
[2]: https://github.com/lu-zero/udev/blob/master/src/libudev-enumerate.c?utm_source=chatgpt.com "udev/src/libudev-enumerate.c at master - GitHub"
