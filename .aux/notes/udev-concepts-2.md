Here is an explanation of each of the udev-related concepts you listed. udev is the device manager for the Linux kernel, and these terms are commonly used in udev rules and device management:

### 1. **action**
- Represents the type of event that triggered the udev rule. Common actions include:
- `add`: A device was added to the system.
- `remove`: A device was removed from the system.
- `change`: A device's state has changed.

### 2. **devlinks**
   - A list of symbolic links pointing to the device node. These links can be used as aliases or additional access points for the device.

### 3. **devnode**
   - Refers to the device file in `/dev` that represents the device. For example:
     - `/dev/sda` for a hard disk.
     - `/dev/ttyUSB0` for a USB serial device.

### 4. **devnum**
   - The device number (major and minor number pair) assigned by the kernel. This is used internally by the system to identify devices uniquely.

### 5. **devpath**
   - The kernel's device path for the device. It represents the physical location of the device in the system's hardware topology.

### 6. **devtype**
   - The type of device being processed. Examples include:
     - `disk` for storage devices.
     - `partition` for partitions on a disk.

### 7. **driver**
   - The kernel driver associated with the device. If the device is bound to a specific driver, this value will contain the driver's name.

### 8. **parent**
- Refers to the parent device in the device tree. For instance, a USB drive's parent might be the USB hub or controller it is connected to.

### 9. **property**
   - A key-value pair describing attributes of the device. These are often used in udev rules to match devices based on properties like `ID_VENDOR`, `ID_MODEL`, or `ID_SERIAL`.

### 10. **subsystem**
   - The kernel subsystem to which the device belongs. Examples include:
     - `block` for storage devices.
     - `usb` for USB devices.
     - `net` for network devices.

### 11. **sysattr**
   - Refers to a specific attribute in the device's `/sys` filesystem directory. These attributes often contain information about the device, such as its state or configuration.

### 12. **sysname**
- The name of the device node as assigned by the kernel. It is often the name of the file under `/dev`, like `sda`, `ttyUSB0`, etc.

### 13. **syspath**
- The path to the device in the `/sys` filesystem, which represents the kernel's view of the device. For example:
     - `/sys/class/net/eth0` for a network interface.
     - `/sys/block/sda` for a storage device.

### 14. **tag**
   - A custom identifier assigned to a device. Tags can be used to group devices or for matching purposes in udev rules.

These terms allow udev to identify, manage, and apply rules for devices dynamically as they are added, removed, or changed in a Linux system. Each concept represents a specific aspect of how the kernel and udev interact with hardware.