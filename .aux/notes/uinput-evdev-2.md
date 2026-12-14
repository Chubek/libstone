To write events back to an input device using **libevdev** and **uinput**, you can use the **uinput kernel module**. The `uinput` module is a Linux kernel feature that allows user-space applications to create and manage virtual input devices. Combined with `libevdev`, you can read events from a real device and write events to a virtual device.

Here’s how you can achieve it:

---

## **Workflow to Write Events with libevdev and uinput**

1. **Enable the uinput module**:
- Load the `uinput` kernel module if it’s not already loaded:
```bash
sudo modprobe uinput
```

2. **Open the input device (if applicable)**:
- Use `libevdev` to read events from a real device (e.g., `/dev/input/eventX`).

3. **Create a virtual device with uinput**:
- Use the `uinput` interface to create a virtual input device. This involves:
- Opening `/dev/uinput`.
- Configuring the device capabilities (e.g., EV_KEY for key events, EV_REL for relative motion).
- Writing a device description with `UI_DEV_SETUP` or `UI_DEV_CREATE`.

4. **Write events to the virtual device**:
- Use `write()` to send input events to the uinput device.

5. **Synchronize events**:
- Write a synchronization (`EV_SYN`) event after sending other events to indicate the end of an event packet.

6. **Clean up**:
- Close the uinput device using `UI_DEV_DESTROY`.

---

## **Code Example**

Here’s a complete example that demonstrates creating a virtual keyboard using `uinput` and sending key press/release events:

```c
#include <libevdev/libevdev-uinput.h>
#include <libevdev/libevdev.h>
#include <linux/uinput.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>

int main() {
int uinput_fd;
struct uinput_user_dev uidev;
struct input_event ev;

// Open the uinput device
uinput_fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
if (uinput_fd < 0) {
perror("Failed to open /dev/uinput");
return EXIT_FAILURE;
}

// Enable key events for the virtual device
if (ioctl(uinput_fd, UI_SET_EVBIT, EV_KEY) < 0) {
perror("Failed to set EV_KEY");
return EXIT_FAILURE;
}
if (ioctl(uinput_fd, UI_SET_KEYBIT, KEY_A) < 0) {
perror("Failed to set KEY_A");
return EXIT_FAILURE;
}

// Set up the virtual device
memset(&uidev, 0, sizeof(uidev));
snprintf(uidev.name, UINPUT_MAX_NAME_SIZE, "Virtual Keyboard");
uidev.id.bustype = BUS_USB;
uidev.id.vendor = 0x1234;
uidev.id.product = 0x5678;
uidev.id.version = 1;

if (write(uinput_fd, &uidev, sizeof(uidev)) < 0) {
perror("Failed to write device setup");
return EXIT_FAILURE;
}

if (ioctl(uinput_fd, UI_DEV_CREATE) < 0) {
perror("Failed to create uinput device");
return EXIT_FAILURE;
}

printf("Virtual keyboard created. Sending events...\n");

// Simulate a key press (KEY_A)
memset(&ev, 0, sizeof(ev));
ev.type = EV_KEY;
ev.code = KEY_A;
ev.value = 1; // Key press
if (write(uinput_fd, &ev, sizeof(ev)) < 0) {
perror("Failed to write key press");
return EXIT_FAILURE;
}

// Synchronize the event
memset(&ev, 0, sizeof(ev));
ev.type = EV_SYN;
ev.code = SYN_REPORT;
ev.value = 0;
if (write(uinput_fd, &ev, sizeof(ev)) < 0) {
perror("Failed to write sync event");
return EXIT_FAILURE;
}

// Simulate a key release (KEY_A)
memset(&ev, 0, sizeof(ev));
ev.type = EV_KEY;
ev.code = KEY_A;
ev.value = 0; // Key release
if (write(uinput_fd, &ev, sizeof(ev)) < 0) {
perror("Failed to write key release");
return EXIT_FAILURE;
}

// Synchronize the event
memset(&ev, 0, sizeof(ev));
ev.type = EV_SYN;
ev.code = SYN_REPORT;
ev.value = 0;
if (write(uinput_fd, &ev, sizeof(ev)) < 0) {
perror("Failed to write sync event");
return EXIT_FAILURE;
}

printf("Key press and release events sent.\n");

// Destroy the virtual device
if (ioctl(uinput_fd, UI_DEV_DESTROY) < 0) {
perror("Failed to destroy uinput device");
return EXIT_FAILURE;
}

close(uinput_fd);
printf("Virtual keyboard destroyed.\n");

return EXIT_SUCCESS;
}
```

---

## **Explanation of the Code**

1. **Opening `/dev/uinput`**:
- The `/dev/uinput` file is used to interact with the uinput subsystem. It requires write permissions.

2. **Enabling Event Types**:
- Use `ioctl` to enable specific event types and codes that your virtual device will support.
- For example, `EV_KEY` and `KEY_A` are enabled to send key press/release events for the `A` key.

3. **Setting Up the Device**:
- A `uinput_user_dev` structure is filled with device details (e.g., name, vendor ID, product ID).
- This structure is written to `/dev/uinput` to define the device.

4. **Creating the Device**:
- The `UI_DEV_CREATE` ioctl command finalizes the creation of the virtual device.

5. **Sending Events**:
- Use `write()` to send `struct input_event` structures to the virtual device. Each event consists of:
- `type`: The type of event (e.g., `EV_KEY`).
- `code`: The specific event code (e.g., `KEY_A`).
- `value`: The event value (e.g., `1` for key press, `0` for key release).

6. **Synchronizing Events**:
- Write a synchronization event (`EV_SYN` with `SYN_REPORT`) after sending a batch of events to signal the end of an event packet.

7. **Destroying the Device**:
- Use `UI_DEV_DESTROY` to remove the virtual device.

---

## **Example Output**

When you run the program, the virtual keyboard will be created, and key press/release events for the `A` key will be sent. You can verify this by running the following command in another terminal:

```bash
sudo evtest /dev/input/eventX
```

Replace `/dev/input/eventX` with the event file corresponding to the virtual keyboard. You should see the key press and release events for the `A` key.

---

## **Further Notes**

- **Permissions**: Ensure your program has write access to `/dev/uinput`. You may need to run it as `root` or adjust permissions.
- **Custom Devices**: You can extend this logic to create more complex virtual devices (e.g., mice, joysticks).
- **Integration with libevdev**: You can read events from a real device using `libevdev` and forward them to the virtual device using uinput, simulating the real device.

By combining `libevdev` and `uinput`, you can create powerful applications that manipulate input devices and generate synthetic events in Linux.