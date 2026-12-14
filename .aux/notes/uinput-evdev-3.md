### **Writing Input Events via `libevdev` and `uinput`**

To **synthesize input events** (e.g., simulating key presses, mouse movements) on Linux, you combine:
1. **`libevdev`** → Creates and manages virtual input devices.  
2. **`uinput`** → Kernel module that allows injecting events into the input subsystem.  

---

## **Step-by-Step Workflow**
### **1. Check `uinput` Kernel Module**
Ensure the `uinput` module is loaded:
```bash
sudo modprobe uinput
lsmod | grep uinput  # Verify it's loaded
```
If missing, enable it permanently:
```bash
echo "uinput" | sudo tee /etc/modules-load.d/uinput.conf
```

---

### **2. Create a Virtual Input Device**
Use `libevdev` to define a virtual device (e.g., a keyboard).

#### **Example: Virtual Keyboard Setup**
```c
#include <libevdev/libevdev.h>
#include <libevdev/libevdev-uinput.h>
#include <fcntl.h>
#include <unistd.h>

int create_virtual_keyboard() {
    struct libevdev *dev = libevdev_new();
    libevdev_set_name(dev, "Virtual Keyboard");
    libevdev_set_id_vendor(dev, 0x1234);  // Fake vendor ID
    libevdev_set_id_product(dev, 0x5678); // Fake product ID

    // Enable key events (e.g., KEY_A, KEY_ENTER)
    libevdev_enable_event_type(dev, EV_KEY);
    libevdev_enable_event_code(dev, EV_KEY, KEY_A, NULL);
    libevdev_enable_event_code(dev, EV_KEY, KEY_ENTER, NULL);

    // Create the uinput device
    struct libevdev_uinput *uidev;
    int err = libevdev_uinput_create_from_device(
        dev,
        LIBEVDEV_UINPUT_OPEN_MANAGED,
        &uidev
    );

    if (err != 0) {
        fprintf(stderr, "Failed to create uinput device: %s\n", strerror(-err));
        return -1;
    }

    printf("Virtual keyboard created: %s\n", libevdev_uinput_get_devnode(uidev));
    return 0;
}
```

---

### **3. Inject Input Events**
Use `libevdev_uinput_write_event()` to send events (e.g., key press/release).

#### **Example: Simulating `KEY_A` Press and Release**
```c
void simulate_key_press(struct libevdev_uinput *uidev, int keycode) {
    // Press key
    libevdev_uinput_write_event(uidev, EV_KEY, keycode, 1);
    libevdev_uinput_write_event(uidev, EV_SYN, SYN_REPORT, 0);

    // Release key (after a delay)
    usleep(100000); // 100ms delay
    libevdev_uinput_write_event(uidev, EV_KEY, keycode, 0);
    libevdev_uinput_write_event(uidev, EV_SYN, SYN_REPORT, 0);
}

int main() {
    struct libevdev_uinput *uidev;
    // ... (create uidev as shown above)

    simulate_key_press(uidev, KEY_A);  // Press/release 'A'
    simulate_key_press(uidev, KEY_ENTER); // Press/release 'ENTER'

    libevdev_uinput_destroy(uidev);
    return 0;
}
```

---

## **Key Functions**
| Function | Purpose |
|----------|---------|
| `libevdev_new()` | Creates a new input device definition. |
| `libevdev_enable_event_type()` | Enables event types (e.g., `EV_KEY`). |
| `libevdev_enable_event_code()` | Enables specific keys/buttons. |
| `libevdev_uinput_create_from_device()` | Creates a `uinput` device from the definition. |
| `libevdev_uinput_write_event()` | Sends an input event (e.g., key press). |
| `libevdev_uinput_destroy()` | Cleans up the virtual device. |

---

## **Full Example: Virtual Keyboard**
```c
#include <libevdev/libevdev.h>
#include <libevdev/libevdev-uinput.h>
#include <stdio.h>
#include <unistd.h>

int main() {
    // 1. Define a virtual keyboard
    struct libevdev *dev = libevdev_new();
    libevdev_set_name(dev, "Virtual Keyboard");
    libevdev_set_id_vendor(dev, 0x1234);
    libevdev_set_id_product(dev, 0x5678);

    // Enable key events
    libevdev_enable_event_type(dev, EV_KEY);
    libevdev_enable_event_code(dev, EV_KEY, KEY_A, NULL);
    libevdev_enable_event_code(dev, EV_KEY, KEY_ENTER, NULL);

    // 2. Create the uinput device
    struct libevdev_uinput *uidev;
    int err = libevdev_uinput_create_from_device(
        dev,
        LIBEVDEV_UINPUT_OPEN_MANAGED,
        &uidev
    );
    if (err != 0) {
        fprintf(stderr, "Error: %s\n", strerror(-err));
        return 1;
    }

    // 3. Simulate key presses
    printf("Press 'A' and 'ENTER'...\n");
    libevdev_uinput_write_event(uidev, EV_KEY, KEY_A, 1);    // Press A
    libevdev_uinput_write_event(uidev, EV_SYN, SYN_REPORT, 0);
    usleep(100000); // 100ms delay
    libevdev_uinput_write_event(uidev, EV_KEY, KEY_A, 0);    // Release A
    libevdev_uinput_write_event(uidev, EV_SYN, SYN_REPORT, 0);

    libevdev_uinput_write_event(uidev, EV_KEY, KEY_ENTER, 1); // Press ENTER
    libevdev_uinput_write_event(uidev, EV_SYN, SYN_REPORT, 0);
    usleep(100000);
    libevdev_uinput_write_event(uidev, EV_KEY, KEY_ENTER, 0); // Release ENTER
    libevdev_uinput_write_event(uidev, EV_SYN, SYN_REPORT, 0);

    // 4. Cleanup
    libevdev_uinput_destroy(uidev);
    return 0;
}
```

---

## **Compilation & Permissions**
1. **Compile with `libevdev`**:
   ```bash
   gcc virtual_keyboard.c -o virtual_keyboard -levdev
   ```
2. **Run as root** (or grant `uinput` access):
   ```bash
   sudo ./virtual_keyboard
   ```
   To avoid `sudo`, add your user to the `input` group:
   ```bash
   sudo usermod -aG input $USER
   ```

---

## **Advanced Use Cases**
- **Virtual Mouse**:  
  Enable `EV_REL` (relative movement) and `EV_KEY` (buttons).  
  ```c
  libevdev_enable_event_type(dev, EV_REL);
  libevdev_enable_event_code(dev, EV_REL, REL_X, NULL);
  libevdev_enable_event_code(dev, EV_REL, REL_Y, NULL);
  ```
- **Gamepad Emulation**:  
  Use `EV_ABS` for joystick axes and `EV_KEY` for buttons.  

---

## **Troubleshooting**
- **Permission Denied**: Ensure `uinput` permissions (`/dev/uinput`).  
- **Missing Events**: Verify `libevdev_enable_event_code()` is called for all keys.  
- **No Effect**: Check if another application is grabbing input (e.g., X11/Wayland).  

Let me know if you need further refinements!