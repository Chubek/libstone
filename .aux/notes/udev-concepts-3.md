Here's an explanation of each of these **udev** concepts and what they represent:

### **1. `action`**  
- **What it does**: Specifies the type of event that occurred for a device.  
- **Possible values**: `add` (device connected), `remove` (device disconnected), `change` (device state changed), `move` (device renamed/reparented), `bind`/`unbind` (driver bound/unbound).  

### **2. `devlinks`**  
- **What it does**: Lists symbolic links (symlinks) in `/dev` that point to the device node.  
- **Example**: `/dev/disk/by-id/...`, `/dev/serial/by-path/...`  

### **3. `devnode`**  
- **What it does**: The actual device node name in `/dev` (e.g., `sda`, `ttyUSB0`).  
- **Example**: If a USB disk appears as `/dev/sdb`, `devnode` would be `sdb`.  

### **4. `devnum`**  
- **What it does**: The major and minor device numbers (used by the kernel to identify devices).  
- **Format**: `<major>:<minor>` (e.g., `8:0` for `/dev/sda`).  

### **5. `devpath`**  
- **What it does**: The relative path under `/sys` representing the device hierarchy.  
- **Example**: `/devices/pci0000:00/0000:00:14.0/usb1/1-2/1-2.3`  

### **6. `devtype`**  
- **What it does**: Specifies the device type (if applicable).  
- **Example**: `disk`, `partition`, `usb_device`.  

### **7. `driver`**  
- **What it does**: The kernel driver currently bound to the device.  
- **Example**: `usb-storage`, `ehci-pci`.  

### **8. `parent`**  
- **What it does**: References the parent device in `/sys` hierarchy (useful for nested devices).  
- **Example**: A USB mouse’s parent might be a USB hub.  

### **9. `property`**  
- **What it does**: Key-value pairs (`KEY=value`) containing device metadata (from kernel or udev rules).  
- **Example**: `ID_VENDOR=Logitech`, `ID_MODEL=G502`.  

### **10. `subsystem`**  
- **What it does**: The kernel subsystem managing the device.  
- **Examples**: `usb`, `block`, `input`, `tty`, `net`.  

### **11. `sysattr`**  
- **What it does**: Attributes of the device in `/sys` (readable/writable files under `/sys/...`).  
- **Example**: `power/control`, `speed` (for USB devices).  

### **12. `sysname`**  
- **What it does**: The name of the device directory in `/sys`.  
- **Example**: For `/sys/block/sda`, `sysname` is `sda`.  

### **13. `syspath`**  
- **What it does**: The full absolute path to the device in `/sys`.  
- **Example**: `/sys/devices/pci0000:00/0000:00:1a.0/usb1/1-1`.  

### **14. `tag`**  
- **What it does**: Labels attached to a device by udev rules (used for filtering).  
- **Example**: `systemd`, `uaccess`, `seat` (for multi-seat systems).  

### **Summary Table**  

| **Concept** | **Description** | **Example** |
|-------------|----------------|-------------|
| `action`    | Event type (`add`, `remove`, etc.) | `add` |
| `devlinks`  | Symlinks pointing to the device | `/dev/disk/by-uuid/...` |
| `devnode`   | Device node name (`/dev/...`) | `sda1` |
| `devnum`    | Major:minor device number | `8:1` |
| `devpath`   | Relative path in `/sys` | `/devices/.../usb1/1-1` |
| `devtype`   | Device type | `disk` |
| `driver`    | Kernel driver in use | `usbhid` |
| `parent`    | Parent device in `/sys` | `../usb1/1-1` |
| `property`  | Metadata key-value pairs | `ID_SERIAL=12345` |
| `subsystem` | Kernel subsystem | `block` |
| `sysattr`   | `/sys` device attributes | `power/control` |
| `sysname`   | Device name in `/sys` | `ttyUSB0` |
| `syspath`   | Full `/sys` path | `/sys/devices/.../ttyUSB0` |
| `tag`       | Labels for filtering | `systemd` |

These concepts are used in **udev rules** (`/etc/udev/rules.d/`) to match and act on device events dynamically. Let me know if you need further clarification!