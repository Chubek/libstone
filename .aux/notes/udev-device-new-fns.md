Here’s a detailed breakdown of how each of these **libudev** creation functions works:

---

### 🔄 `udev_device_new_from_syspath(udev, syspath)`

* **What it does:** Creates a `udev_device` from a sysfs path (e.g., `/sys/devices/.../event6`).
* **How it works:** Reads the `uevent` file in that sysfs directory, populates the device’s metadata, and consults udev's internal database to apply any rule-based properties and tags ([freedesktop.org][1]).

---

### 🆔 `udev_device_new_from_device_id(udev, id)`

* **What it does:** Reconstructs a device from a special **device ID** string.
* **Accepted formats include:**

  * `b8:2` → block device with major:minor `8:2`
  * `c128:1` → character device major:minor `128:1`
  * `n3` → network interface with ifindex `3`
  * `+sound:card29` → subsystem `sound`, sysname `card29` ([freedesktop.org][1])

---

### 🔢 `udev_device_new_from_devnum(udev, type, devnum)`

* **Creates** a device object using its **device number** (`dev_t`, i.e. major/minor).
* **`type`** is `'b'` for block devices or `'c'` for character devices. Libudev locates the corresponding sysfs entry ([freedesktop.org][1]).

---

### 📡 `udev_device_new_from_subsystem_sysname(udev, subsystem, sysname)`

* **Looks up** a device by **subsystem name** (e.g., `"usb"`, `"input"`) and **kernel sysname** (e.g., `"sda1"`, `"event6"`).
* Results in a full `udev_device` representing that specific node ([freedesktop.org][1]).

---

### 🌐 `udev_device_new_from_environment(udev)`

* **Instantiates** a device based on **environment variables** from the current execution environment (like you’d get in a udev event).
* Requires essential environment keys: `DEVPATH`, `SUBSYSTEM`, `ACTION`, and `SEQNUM`.
* Typically used by udev-based daemons handling real-time events ([freedesktop.org][1]).

---

### 🔁 Common Workflow After Creation

Regardless of creation method:

1. You get a fully populated `udev_device` with sysfs attributes, udev properties, devnode, links, etc.
2. You must later clean up with `udev_device_unref()` to free the object.

---

### ✅ When to Use Which Function

* **Already have sysfs path?** → `udev_device_new_from_syspath()`
* **Know dev type & major/minor?** → `udev_device_new_from_devnum()`
* **Know subsystem + sysname?** → `udev_device_new_from_subsystem_sysname()`
* **Have standardized device ID string?** → `udev_device_new_from_device_id()`
* **Handling live udev events?** → `udev_device_new_from_environment()`

---

### 📋 Quick Summary

| Function                     | Input                 | Use Case                                            |
| ---------------------------- | --------------------- | --------------------------------------------------- |
| `new_from_syspath`           | Sysfs path            | You know the device’s sysfs location                |
| `new_from_devnum`            | Type + dev\_t         | You have major/minor and type (char/block)          |
| `new_from_subsystem_sysname` | Subsystem + sysname   | You know the class and kernel-reported name         |
| `new_from_device_id`         | Device ID string      | You have a portable ID (major\:minor, netif index…) |
| `new_from_environment`       | Env vars (udev event) | Creating device from a live udev event in daemon    |

---

In all cases, these functions integrate sysfs metadata and apply udev database/rules to produce a complete device abstraction.

[1]: https://www.freedesktop.org/software/systemd/man/udev_device_new_from_syspath.html?utm_source=chatgpt.com "udev_device_new_from_syspath - Freedesktop.org"
