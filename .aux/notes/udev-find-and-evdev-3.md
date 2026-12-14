### **Finding `/dev/input/eventX` for a Keyboard by Name Using `libudev`**

If you have the keyboard name (e.g., "Logitech USB Keyboard") and need to find its corresponding `/dev/input/eventX` device node, you can use `libudev` to search the `/sys` hierarchy and match properties.

---

## **Step-by-Step Approach**
1. **Enumerate all input devices** (`subsystem == "input"`).  
2. **Filter devices** by:
- `ID_INPUT_KEYBOARD=1` (ensures it’s a keyboard).  
- `NAME` property (matches the keyboard name).  
3. **Extract the `devnode`** (`/dev/input/eventX`).  

---

## **Example Code**
```c
#include <libudev.h>
#include <stdio.h>
#include <string.h>

const char *find_keyboard_event_node(const char *keyboard_name) {
struct udev *udev = udev_new();
if (!udev) return NULL;

struct udev_enumerate *enumerate = udev_enumerate_new(udev);
udev_enumerate_add_match_subsystem(enumerate, "input"); // Filter input devices
udev_enumerate_add_match_property(enumerate, "ID_INPUT_KEYBOARD", "1"); // Only keyboards
udev_enumerate_scan_devices(enumerate);

struct udev_list_entry *devices = udev_enumerate_get_list_entry(enumerate);
struct udev_list_entry *entry;

const char *event_node = NULL;

udev_list_entry_foreach(entry, devices) {
const char *syspath = udev_list_entry_get_name(entry);
struct udev_device *dev = udev_device_new_from_syspath(udev, syspath);

// Check if this is an event device (e.g., event0, event1)
const char *devnode = udev_device_get_devnode(dev);
if (!devnode) {
udev_device_unref(dev);
continue;
}

// Get the parent input device (to check the name)
struct udev_device *parent = udev_device_get_parent_with_subsystem_devtype(dev, "input", NULL);
if (!parent) {
udev_device_unref(dev);
continue;
}

// Compare the device name (e.g., "Logitech USB Keyboard")
const char *name = udev_device_get_property_value(parent, "NAME");
if (name && strstr(name, keyboard_name) != NULL) {
event_node = strdup(devnode); // Return a persistent copy
udev_device_unref(dev);
break;
}

udev_device_unref(dev);
}

udev_enumerate_unref(enumerate);
udev_unref(udev);
return event_node; // Caller must free() this later
}

int main() {
const char *keyboard_name = "Logitech USB Keyboard";
const char *event_node = find_keyboard_event_node(keyboard_name);

if (event_node) {
printf("Keyboard '%s' is at %s\n", keyboard_name, event_node);
free((void *)event_node); // Free the strdup()'d string
    } else {
        printf("Keyboard not found.\n");
    }

    return 0;
}
```

---

## **Key Steps Explained**
### **1. Filter Input Devices**
```c
udev_enumerate_add_match_subsystem(enumerate, "input");
udev_enumerate_add_match_property(enumerate, "ID_INPUT_KEYBOARD", "1");
```
- Restricts enumeration to **input devices** marked as keyboards.

### **2. Check Device Node**
```c
const char *devnode = udev_device_get_devnode(dev);
```
- Gets `/dev/input/eventX` if it exists (not all `input` devices have one).

### **3. Get Parent Device for Name**
```c
struct udev_device *parent = udev_device_get_parent_with_subsystem_devtype(dev, "input", NULL);
const char *name = udev_device_get_property_value(parent, "NAME");
```
- The **actual keyboard name** is usually stored in the **parent device** (not the `eventX` node itself).  
- Example `NAME`: `"Logitech USB Keyboard"` (enclosed in quotes).

### **4. String Matching**
```c
if (name && strstr(name, keyboard_name) != NULL)
```
- Uses `strstr()` for partial matches (adjust logic if exact matching is needed).

---

## **Alternative: Using `libevdev` (If Already Opened)**
If you’re using `libevdev`, you can get the device name directly:
```c
struct libevdev *dev;
libevdev_new_from_fd(fd, &dev);
const char *name = libevdev_get_name(dev); // "Logitech USB Keyboard"
```

---

## **Common Pitfalls**
1. **Permissions**: Ensure your program has read access to `/dev/input/event*` (typically requires `root` or `input` group membership).  
   ```sh
   sudo usermod -aG input $USER
   ```
2. **Exact vs. Partial Matching**:  
   - `strstr()` checks for substrings. Use `strcmp()` for exact matches.  
3. **Memory Management**:  
   - `strdup()` allocates a new string for the `devnode` (must be `free()`’d later).  

---

## **Final Notes**
- This method works for **keyboards, mice, and other input devices** (adjust `ID_INPUT_*` properties accordingly).  
- For **multiple keyboards**, extend the code to return a list of devices.  
- Use `udevadm info` to debug device properties:
  ```sh
  udevadm info -a -p /sys/class/input/event3
  ```

Let me know if you need further refinements!