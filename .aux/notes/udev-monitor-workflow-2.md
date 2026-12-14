### **`libudev` Monitor Functions: Real-time Device Event Monitoring**

`libudev` provides functions to **monitor device events in real-time** (e.g., plugging in a USB drive, removing a disk). This is done using a **`udev_monitor`**, which listens for kernel uevents and filters them based on rules.

---

## **Core Workflow with `udev_monitor`**
1. **Create a monitor** → Attach to the kernel’s `netlink` socket for uevents.
2. **Apply filters** → Only listen for specific events (e.g., `usb` subsystem, `block` devices).
3. **Enable receiving** → Start listening for events.
4. **Get the file descriptor (`fd`)** → Used with `poll()`/`select()` for event-driven handling.
5. **Receive events** → Process device connections/disconnections.
6. **Clean up** → Free resources when done.

---

## **Key Functions Explained**

### **1. `udev_monitor_new_from_netlink()`**
- **Purpose**: Creates a new `udev_monitor` connected to the kernel’s `netlink` socket.
- **Arguments**:
- `udev`: The main `udev` context.
- `name`: Usually `"udev"` (for kernel events) or `"kernel"` (for low-level events).
- **Example**:
```c
struct udev_monitor *mon = udev_monitor_new_from_netlink(udev, "udev");
```

### **2. `udev_monitor_filter_add_match_subsystem_devtype()`**
- **Purpose**: Filters events by **subsystem** (e.g., `usb`, `block`) and optionally **device type** (e.g., `disk`, `partition`).
- **Example** (listen for USB storage devices):
```c
udev_monitor_filter_add_match_subsystem_devtype(mon, "usb", "usb_device");
```

### **3. `udev_monitor_filter_add_match_tag()`**
- **Purpose**: Filters events by **tag** (e.g., `uaccess` for user-accessible devices).
- **Example** (listen for devices tagged with `seat` for multi-seat systems):
```c
udev_monitor_filter_add_match_tag(mon, "seat");
```

### **4. `udev_monitor_filter_remove()`**
- **Purpose**: Removes **all** previously set filters.
- **Example**:
```c
udev_monitor_filter_remove(mon);
```

### **5. `udev_monitor_filter_update()`**
- **Purpose**: Applies changes after modifying filters (required after `add`/`remove`).
- **Example**:
```c
udev_monitor_filter_update(mon);
```

### **6. `udev_monitor_enable_receiving()`**
- **Purpose**: Starts receiving events after filters are set.
- **Example**:
```c
udev_monitor_enable_receiving(mon);
```

### **7. `udev_monitor_get_fd()`**
- **Purpose**: Gets the **file descriptor (`fd`)** for the monitor (used with `poll()`/`select()`).
- **Example** (typical event loop):
```c
int fd = udev_monitor_get_fd(mon);
struct pollfd pfd = { .fd = fd, .events = POLLIN };
while (poll(&pfd, 1, -1) > 0) {
struct udev_device *dev = udev_monitor_receive_device(mon);
// Handle device event
}
```

### **8. `udev_monitor_receive_device()`**
- **Purpose**: Returns a `udev_device` representing the **latest event** (e.g., `add`, `remove`).
- **Example**:
```c
struct udev_device *dev = udev_monitor_receive_device(mon);
if (dev) {
printf("Event: %s\n", udev_device_get_action(dev));
udev_device_unref(dev);
}
```

### **9. `udev_monitor_set_receive_buffer_size()`**
- **Purpose**: Adjusts the **socket buffer size** (helps avoid missing events under heavy load).
- **Example**:
```c
udev_monitor_set_receive_buffer_size(mon, 2 * 1024 * 1024); // 2MB
```

### **10. `udev_monitor_ref()` / `udev_monitor_unref()`**
- **Purpose**: Manages reference counting (increments/decrements).
- **Example** (cleanup):
```c
udev_monitor_unref(mon); // Free monitor
```

---

## **Full Example: Monitoring USB Device Events**
```c
#include <libudev.h>
#include <stdio.h>
#include <poll.h>

int main() {
struct udev *udev = udev_new();
struct udev_monitor *mon = udev_monitor_new_from_netlink(udev, "udev");

// Filter for USB devices
udev_monitor_filter_add_match_subsystem_devtype(mon, "usb", NULL);
udev_monitor_enable_receiving(mon);

int fd = udev_monitor_get_fd(mon);
struct pollfd pfd = { .fd = fd, .events = POLLIN };

while (1) {
poll(&pfd, 1, -1); // Wait indefinitely for events

struct udev_device *dev = udev_monitor_receive_device(mon);
if (!dev) continue;

const char *action = udev_device_get_action(dev);
const char *devpath = udev_device_get_devpath(dev);

printf("Device event: %s (%s)\n", action, devpath);
udev_device_unref(dev);
}

udev_monitor_unref(mon);
udev_unref(udev);
return 0;
}
```

### **Typical Output**
```
Device event: add (/devices/pci0000:00/0000:00:14.0/usb1/1-1)
Device event: remove (/devices/pci0000:00/0000:00:14.0/usb1/1-1)
```

---

## **Summary Table**
| **Function** | **Purpose** |
|--------------|------------|
| `udev_monitor_new_from_netlink()` | Creates a monitor for kernel uevents. |
| `udev_monitor_filter_add_match_subsystem_devtype()` | Filters by subsystem/devtype. |
| `udev_monitor_filter_add_match_tag()` | Filters by tag (e.g., `uaccess`). |
| `udev_monitor_filter_remove()` | Clears all filters. |
| `udev_monitor_filter_update()` | Applies filter changes. |
| `udev_monitor_enable_receiving()` | Starts listening for events. |
| `udev_monitor_get_fd()` | Gets the monitor’s file descriptor. |
| `udev_monitor_receive_device()` | Gets the latest device event. |
| `udev_monitor_set_receive_buffer_size()` | Adjusts buffer size. |
| `udev_monitor_unref()` | Releases the monitor. |

This workflow is used in **device managers**, **hotplug scripts**, and **system monitoring tools** (e.g., `udevadm monitor`). Let me know if you need further details!