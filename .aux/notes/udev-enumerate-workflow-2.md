### **Common Workflow in `libudev` (Device Enumeration & Filtering)**  

The `libudev` library allows programs to monitor and query devices managed by `udev`. Below is a typical workflow when using `libudev` to enumerate and filter devices:

---

### **1. Create a `udev_enumerate` Context**  
First, obtain a **`udev` context** and create an **enumerator** object to scan devices.

```c
struct udev *udev = udev_new();  // Main udev context
struct udev_enumerate *enumerate = udev_enumerate_new(udev);  // Enumerator
```

- **`udev_new()`** → Creates a new `udev` context (required for most operations).  
- **`udev_enumerate_new()`** → Creates a new enumerator for scanning devices.  

---

### **2. Add Match Filters**  
Use **`udev_enumerate_add_match_*`** functions to filter devices based on properties, subsystems, tags, etc.

```c
// Match devices in the "usb" subsystem
udev_enumerate_add_match_subsystem(enumerate, "usb");

// Match devices with a specific property (e.g., vendor ID)
udev_enumerate_add_match_property(enumerate, "ID_VENDOR_ID", "1234");

// Match devices with a specific sysattr (e.g., power/control)
udev_enumerate_add_match_sysattr(enumerate, "power/control", "on");

// Match devices with a specific tag (e.g., "uaccess")
udev_enumerate_add_match_tag(enumerate, "uaccess");

// Match devices under a specific parent (e.g., USB hub)
udev_enumerate_add_match_parent(enumerate, parent_device);

// Exclude devices from a subsystem (e.g., ignore "input")
udev_enumerate_add_nomatch_subsystem(enumerate, "input");
```

#### **Common Match Functions**:
| Function | Purpose |
|----------|---------|
| `udev_enumerate_add_match_subsystem()` | Match devices in a subsystem (`usb`, `block`, `input`). |
| `udev_enumerate_add_match_property()` | Match devices with a property (`ID_VENDOR=...`). |
| `udev_enumerate_add_match_sysattr()` | Match devices with a `/sys` attribute (e.g., `speed`). |
| `udev_enumerate_add_match_tag()` | Match devices with a specific tag (`uaccess`). |
| `udev_enumerate_add_match_parent()` | Match devices under a parent device. |
| `udev_enumerate_add_nomatch_subsystem()` | Exclude devices from a subsystem. |
| `udev_enumerate_add_nomatch_sysattr()` | Exclude devices with a specific `/sys` attribute. |

---

### **3. Scan Devices**  
After setting filters, trigger the scan:

```c
udev_enumerate_scan_devices(enumerate);  // Scan /sys for devices
// OR (for subsystems)
udev_enumerate_scan_subsystems(enumerate);  // Scan subsystems
```

- **`udev_enumerate_scan_devices()`** → Scans `/sys` for devices matching the filters.  
- **`udev_enumerate_scan_subsystems()`** → Scans for subsystems instead of individual devices.  

---

### **4. Get Results as a Linked List**  
Retrieve the filtered devices as a **linked list** of `udev_list_entry`:

```c
struct udev_list_entry *devices = udev_enumerate_get_list_entry(enumerate);
struct udev_list_entry *entry;

udev_list_entry_foreach(entry, devices) {
const char *syspath = udev_list_entry_get_name(entry);  // /sys path
struct udev_device *dev = udev_device_new_from_syspath(udev, syspath);

// Extract device info (e.g., devnode, properties)
const char *devnode = udev_device_get_devnode(dev);
const char *devtype = udev_device_get_devtype(dev);

printf("Found device: %s (%s)\n", devnode, devtype);

udev_device_unref(dev);  // Release device
}
```

- **`udev_enumerate_get_list_entry()`** → Returns a list of matching devices (as `syspath` entries).  
- **`udev_device_new_from_syspath()`** → Converts a `syspath` into a usable `udev_device`.  

---

### **5. Cleanup**  
Release resources when done:

```c
udev_enumerate_unref(enumerate);  // Free enumerator
udev_unref(udev);  // Free udev context
```

- **`udev_enumerate_unref()`** → Decrements reference count (frees if zero).  
- **`udev_unref()`** → Releases the `udev` context.  

---

### **Full Example (USB Device Enumeration)**  
```c
#include <libudev.h>
#include <stdio.h>

int main() {
struct udev *udev = udev_new();
struct udev_enumerate *enumerate = udev_enumerate_new(udev);

// Filter: USB devices with vendor ID 1234
udev_enumerate_add_match_subsystem(enumerate, "usb");
udev_enumerate_add_match_property(enumerate, "ID_VENDOR_ID", "1234");

udev_enumerate_scan_devices(enumerate);

struct udev_list_entry *devices = udev_enumerate_get_list_entry(enumerate);
struct udev_list_entry *entry;

udev_list_entry_foreach(entry, devices) {
const char *syspath = udev_list_entry_get_name(entry);
struct udev_device *dev = udev_device_new_from_syspath(udev, syspath);

printf("Device: %s\n", udev_device_get_devnode(dev));
udev_device_unref(dev);
}

udev_enumerate_unref(enumerate);
udev_unref(udev);
return 0;
}
```

---

### **Summary of Key Functions**
| **Function** | **Purpose** |
|--------------|------------|
| `udev_enumerate_new()` | Create a new enumerator. |
| `udev_enumerate_add_match_*()` | Filter devices by subsystem, property, tag, etc. |
| `udev_enumerate_scan_devices()` | Scan `/sys` for matching devices. |
| `udev_enumerate_get_list_entry()` | Get results as a linked list. |
| `udev_device_new_from_syspath()` | Convert `syspath` to a usable device object. |
| `udev_enumerate_unref()` | Free the enumerator. |

This workflow is commonly used in **device managers**, **monitoring tools**, and **custom udev rule handlers**. Let me know if you need further clarification!