### GPT:

```c
#include <libudev.h>
#include <libevdev/libevdev.h>
#include <libevdev/libevdev-uinput.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>

#define TARGET_KEYBOARD_NAME "FooBoardRGB"
#define TARGET_KEY_CODE KEY_F13
#define MAP_CTRL KEY_LEFTCTRL
#define MAP_T KEY_T

int find_keyboard_event_node(char *output_path, size_t size) {
    struct udev *udev = udev_new();
    if (!udev) return -1;

    struct udev_enumerate *enumerate = udev_enumerate_new(udev);
    udev_enumerate_add_match_subsystem(enumerate, "input");
    udev_enumerate_scan_devices(enumerate);

    struct udev_list_entry *devices = udev_enumerate_get_list_entry(enumerate);
    struct udev_list_entry *dev_list_entry;

    udev_list_entry_foreach(dev_list_entry, devices) {
        const char *path = udev_list_entry_get_name(dev_list_entry);
        struct udev_device *dev = udev_device_new_from_syspath(udev, path);

        const char *devnode = udev_device_get_devnode(dev);
        if (devnode && strstr(devnode, "/event")) {
            int fd = open(devnode, O_RDONLY|O_NONBLOCK);
            if (fd >= 0) {
                struct libevdev *evdev = NULL;
                if (libevdev_new_from_fd(fd, &evdev) == 0) {
                    const char *name = libevdev_get_name(evdev);
                    if (name && strcmp(name, TARGET_KEYBOARD_NAME) == 0) {
                        strncpy(output_path, devnode, size);
                        libevdev_free(evdev);
                        close(fd);
                        udev_device_unref(dev);
                        udev_enumerate_unref(enumerate);
                        udev_unref(udev);
                        return 0;
                    }
                    libevdev_free(evdev);
                }
                close(fd);
            }
        }
        udev_device_unref(dev);
    }

    udev_enumerate_unref(enumerate);
    udev_unref(udev);
    return -1;
}

int main() {
    char event_path[256];
    if (find_keyboard_event_node(event_path, sizeof(event_path)) != 0) {
        fprintf(stderr, "Device not found.\n");
        return 1;
    }

    int fd = open(event_path, O_RDONLY | O_NONBLOCK);
    struct libevdev *dev = NULL;
    libevdev_new_from_fd(fd, &dev);

    // Create uinput virtual device
    struct libevdev *virtual_dev = libevdev_new();
    libevdev_set_name(virtual_dev, "remapper");
    libevdev_enable_event_type(virtual_dev, EV_KEY);
    libevdev_enable_event_code(virtual_dev, EV_KEY, MAP_CTRL, NULL);
    libevdev_enable_event_code(virtual_dev, EV_KEY, MAP_T, NULL);

    struct libevdev_uinput *uidev;
    libevdev_uinput_create_from_device(virtual_dev, LIBEVDEV_UINPUT_OPEN_MANAGED, &uidev);

    struct input_event ev;
    while (1) {
        int rc = libevdev_next_event(dev, LIBEVDEV_READ_FLAG_NORMAL, &ev);
        if (rc == 0 && ev.type == EV_KEY && ev.code == TARGET_KEY_CODE) {
            if (ev.value == 1) { // key down
                libevdev_uinput_write_event(uidev, EV_KEY, MAP_CTRL, 1);
                libevdev_uinput_write_event(uidev, EV_KEY, MAP_T, 1);
            } else if (ev.value == 0) { // key up
                libevdev_uinput_write_event(uidev, EV_KEY, MAP_T, 0);
                libevdev_uinput_write_event(uidev, EV_KEY, MAP_CTRL, 0);
            }
            libevdev_uinput_write_event(uidev, EV_SYN, SYN_REPORT, 0);
        }
        usleep(1000); // avoid busy loop
    }

    libevdev_uinput_destroy(uidev);
    libevdev_free(dev);
    close(fd);
    return 0;
}
```

### Gemini:

```c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <libudev.h>
#include <libevdev/libevdev.h>
#include <libevdev/libevdev-uinput.h>
#include <linux/input.h> // For input event codes like KEY_F13, KEY_LEFTCTRL, KEY_T

// Define the name of the keyboard you want to target
#define TARGET_KEYBOARD_NAME "FooBoardRGB"

// Function to send a single key event (press or release)
// Arguments:
//   uinput_dev: Pointer to the libevdev_uinput device
//   key_code: The key code (e.g., KEY_LEFTCTRL, KEY_T)
//   value: 1 for press, 0 for release
static int send_key_event(struct libevdev_uinput *uinput_dev, unsigned int key_code, int value) {
    // Send the key event
    int rc = libevdev_uinput_write_event(uinput_dev, EV_KEY, key_code, value);
    if (rc < 0) {
        fprintf(stderr, "Failed to write key event (code: %u, value: %d): %s\n", key_code, value, strerror(-rc));
        return rc;
    }
    // Send a synchronization event to ensure the key event is processed
    rc = libevdev_uinput_write_event(uinput_dev, EV_SYN, SYN_REPORT, 0);
    if (rc < 0) {
        fprintf(stderr, "Failed to write SYN event: %s\n", strerror(-rc));
        return rc;
    }
    return 0;
}

int main() {
    struct udev *udev = NULL;
    struct udev_enumerate *enumerate = NULL;
    struct udev_list_entry *devices = NULL;
    struct udev_list_entry *dev_list_entry = NULL;

    struct libevdev *dev = NULL;
    struct libevdev_uinput *uinput_dev = NULL;

    const char *dev_path = NULL;
    int fd = -1;
    int rc = 0;

    printf("Starting keyboard remapper for '%s' (F13 -> Ctrl+T)\n", TARGET_KEYBOARD_NAME);

    // 1. Initialize libudev
    udev = udev_new();
    if (!udev) {
        fprintf(stderr, "Failed to initialize udev\n");
        return 1;
    }

    // Create a udev enumerator
    enumerate = udev_enumerate_new(udev);
    if (!enumerate) {
        fprintf(stderr, "Failed to create udev enumerator\n");
        rc = 1;
        goto cleanup;
    }

    // Add match criteria: subsystem "input"
    udev_enumerate_add_match_subsystem(enumerate, "input");
    // Scan for devices
    udev_enumerate_scan_devices(enumerate);
    // Get the list of devices
    devices = udev_enumerate_get_list_entry(enumerate);

    // Iterate through the devices to find the target keyboard
    udev_list_entry_foreach(dev_list_entry, devices) {
        const char *path = udev_list_entry_get_name(dev_list_entry);
        struct udev_device *udev_dev = udev_device_new_from_syspath(udev, path);
        if (!udev_dev) {
            continue;
        }

        // Check if the device is an input device (e.g., eventX node)
        // and if it has a property ID_INPUT_KEYBOARD set
        const char *id_input = udev_device_get_property_value(udev_dev, "ID_INPUT");
        const char *id_input_keyboard = udev_device_get_property_value(udev_dev, "ID_INPUT_KEYBOARD");
        const char *devnode = udev_device_get_devnode(udev_dev);
        const char *name = udev_device_get_property_value(udev_dev, "ID_VENDOR_ENC"); // Common for human-readable names

        // Fallback to ATTRS{name} if ID_VENDOR_ENC is not present
        if (!name) {
            name = udev_device_get_sysattr_value(udev_dev, "name");
        }

        if (devnode && id_input && strcmp(id_input, "1") == 0 && id_input_keyboard && strcmp(id_input_keyboard, "1") == 0 && name && strcmp(name, TARGET_KEYBOARD_NAME) == 0) {
            dev_path = devnode;
            printf("Found target keyboard '%s' at %s\n", name, dev_path);
            udev_device_unref(udev_dev);
            break;
        }
        udev_device_unref(udev_dev);
    }

    if (!dev_path) {
        fprintf(stderr, "Target keyboard '%s' not found. Exiting.\n", TARGET_KEYBOARD_NAME);
        rc = 1;
        goto cleanup;
    }

    // 2. Open the input event stream using libevdev
    fd = open(dev_path, O_RDWR | O_NONBLOCK); // O_NONBLOCK for non-blocking reads
    if (fd < 0) {
        fprintf(stderr, "Failed to open device %s: %s\n", dev_path, strerror(errno));
        rc = 1;
        goto cleanup;
    }

    rc = libevdev_new_from_fd(fd, &dev);
    if (rc < 0) {
        fprintf(stderr, "Failed to initialize libevdev for %s: %s\n", dev_path, strerror(-rc));
        close(fd);
        rc = 1;
        goto cleanup;
    }

    printf("Successfully opened device: %s (%s)\n", libevdev_get_name(dev), dev_path);

    // Check if the device supports F13
    if (!libevdev_has_event_code(dev, EV_KEY, KEY_F13)) {
        fprintf(stderr, "Device %s does not support KEY_F13. Exiting.\n", libevdev_get_name(dev));
        rc = 1;
        goto cleanup;
    }

    // Grab the device to prevent original F13 events from propagating
    // This is crucial for interception.
    rc = libevdev_grab(dev, LIBEVDEV_GRAB);
    if (rc < 0) {
        fprintf(stderr, "Failed to grab device %s: %s. Another process might be grabbing it.\n", libevdev_get_name(dev), strerror(-rc));
        // We'll proceed without grabbing, but the original F13 might still go through.
        // For a real remapper, this should ideally be an error.
    } else {
        printf("Successfully grabbed device %s.\n", libevdev_get_name(dev));
    }

    // 3. Create a uinput device
    // Clone the input device to create a uinput device with similar capabilities
    rc = libevdev_uinput_new_from_device(dev, LIBEVDEV_UINPUT_OPEN_MANAGED, &uinput_dev);
    if (rc < 0) {
        fprintf(stderr, "Failed to create uinput device: %s\n", strerror(-rc));
        rc = 1;
        goto cleanup;
    }

    // Uinput device can also send keys it doesn't originally have,
    // so we explicitly enable KEY_LEFTCTRL and KEY_T on the uinput device.
    // This ensures they are registered as capabilities for the virtual device.
    if (!libevdev_has_event_code(libevdev_uinput_get_evdev(uinput_dev), EV_KEY, KEY_LEFTCTRL)) {
        libevdev_enable_event_code(libevdev_uinput_get_evdev(uinput_dev), EV_KEY, KEY_LEFTCTRL, NULL);
    }
    if (!libevdev_has_event_code(libevdev_uinput_get_evdev(uinput_dev), EV_KEY, KEY_T)) {
        libevdev_enable_event_code(libevdev_uinput_get_evdev(uinput_dev), EV_KEY, KEY_T, NULL);
    }
    // Re-create the uinput device if capabilities were changed, or just ensure they are set
    // This is handled by libevdev_uinput_new_from_device, but explicit enabling is good practice.

    printf("Successfully created uinput device: %s\n", libevdev_get_name(libevdev_uinput_get_evdev(uinput_dev)));
    printf("Listening for F13 on '%s' to remap to Ctrl+T...\n", TARGET_KEYBOARD_NAME);

    // 4. Main event loop
    struct input_event ev;
    while (1) {
        rc = libevdev_next_event(dev, LIBEVDEV_READ_FLAG_NORMAL | LIBEVDEV_READ_FLAG_BLOCKING, &ev);
        if (rc == LIBEVDEV_READ_STATUS_SYNC) {
            printf("--- SYNCHRONIZED ---\n");
        } else if (rc == LIBEVDEV_READ_STATUS_SUCCESS) {
            // printf("Event: type %d (%s), code %d (%s), value %d\n",
            //        ev.type, libevdev_event_type_get_name(ev.type),
            //        ev.code, libevdev_event_code_get_name(ev.type, ev.code),
            //        ev.value);

            if (ev.type == EV_KEY && ev.code == KEY_F13) {
                if (ev.value == 1) { // Key press
                    printf("F13 pressed on %s! Sending Ctrl+T...\n", TARGET_KEYBOARD_NAME);
                    send_key_event(uinput_dev, KEY_LEFTCTRL, 1); // Ctrl press
                    send_key_event(uinput_dev, KEY_T, 1);        // T press
                } else if (ev.value == 0) { // Key release
                    printf("F13 released on %s! Releasing Ctrl+T...\n", TARGET_KEYBOARD_NAME);
                    send_key_event(uinput_dev, KEY_T, 0);        // T release
                    send_key_event(uinput_dev, KEY_LEFTCTRL, 0); // Ctrl release
                }
            }
        } else if (rc != LIBEVDEV_READ_STATUS_SUCCESS) {
            fprintf(stderr, "Failed to read event: %s\n", strerror(-rc));
            if (rc == -EAGAIN || rc == -EINTR) {
                continue; // Retry if no events available or interrupted
            }
            break; // Exit on other errors
        }
    }

cleanup:
    printf("Cleaning up resources...\n");
    // Free libevdev and uinput resources
    if (uinput_dev) {
        libevdev_uinput_destroy(uinput_dev);
    }
    if (dev) {
        libevdev_free(dev);
    }
    // Close the file descriptor
    if (fd >= 0) {
        close(fd);
    }
    // Free udev resources
    if (enumerate) {
        udev_enumerate_unref(enumerate);
    }
    if (udev) {
        udev_unref(udev);
    }

    return rc;
}
```


### MS Copilot:

```c
/*
 * Minimal example using libudev and libevdev to:
 *   1. Find the input device named "FooBoardRGB" (using udev)
 *   2. Open its event node (e.g. /dev/input/eventX)
 *   3. Watch for F13 key presses on that device only
 *   4. When F13 is pressed, send Ctrl+T (Ctrl down, T down, then T up, Ctrl up)
 *
 * Compile with (assuming pkg-config files are available):
 *   gcc -o foo_map foo_map.c $(pkg-config --cflags --libs libudev libevdev)
 */

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>

#include <libudev.h>
#include <libevdev/libevdev.h>
#include <libevdev/libevdev-uinput.h>

#include <linux/input.h>

#define TARGET_DEVICE_NAME "FooBoardRGB"

int main(void) {
    struct udev *udev = NULL;
    struct udev_enumerate *enumerate = NULL;
    struct udev_list_entry *devices, *entry;
    const char *devnode = NULL;
    int fd = -1;
    struct libevdev *evdev = NULL;
    int rc;

    /* Create udev context */
    udev = udev_new();
    if (!udev) {
        fprintf(stderr, "Unable to create udev context\n");
        return EXIT_FAILURE;
    }

    /* Enumerate input devices */
    enumerate = udev_enumerate_new(udev);
    udev_enumerate_add_match_subsystem(enumerate, "input");
    udev_enumerate_scan_devices(enumerate);
    devices = udev_enumerate_get_list_entry(enumerate);

    /* Loop over all input devices to find one with our target name */
    udev_list_entry_foreach(entry, devices) {
        const char *syspath = udev_list_entry_get_name(entry);
        struct udev_device *dev = udev_device_new_from_syspath(udev, syspath);
        const char *node = udev_device_get_devnode(dev);
        if (node) {
            /* Open device temporarily to check its name via libevdev */
            int tmp_fd = open(node, O_RDONLY | O_NONBLOCK);
            if (tmp_fd < 0) {
                udev_device_unref(dev);
                continue;
            }
            struct libevdev *tmp_evdev = NULL;
            rc = libevdev_new_from_fd(tmp_fd, &tmp_evdev);
            if (rc < 0) {
                close(tmp_fd);
                udev_device_unref(dev);
                continue;
            }

            const char *name = libevdev_get_name(tmp_evdev);
            if (name && strcmp(name, TARGET_DEVICE_NAME) == 0) {
                /* Found our device */
                devnode = node;
                libevdev_free(tmp_evdev);
                close(tmp_fd);
                udev_device_unref(dev);
                break;
            }
            libevdev_free(tmp_evdev);
            close(tmp_fd);
        }
        udev_device_unref(dev);
    }
    udev_enumerate_unref(enumerate);

    if (!devnode) {
        fprintf(stderr, "Device with name '%s' not found\n", TARGET_DEVICE_NAME);
        udev_unref(udev);
        return EXIT_FAILURE;
    }

    /* Open the matching device */
    fd = open(devnode, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        perror("open device node");
        udev_unref(udev);
        return EXIT_FAILURE;
    }
    rc = libevdev_new_from_fd(fd, &evdev);
    if (rc < 0) {
        fprintf(stderr, "Failed to init libevdev (%s)\n", strerror(-rc));
        close(fd);
        udev_unref(udev);
        return EXIT_FAILURE;
    }
    printf("Monitoring device %s (%s)\n", devnode, libevdev_get_name(evdev));

    /*
     * Create a uinput device for injecting events.
     * Using our evdev device as a template ensures that we copy the basic capabilities.
     */
    struct libevdev_uinput *uinput_dev;
    rc = libevdev_uinput_create_from_device(evdev, LIBEVDEV_UINPUT_OPEN_MANAGED, &uinput_dev);
    if (rc < 0) {
        fprintf(stderr, "Failed to create uinput device: %s\n", strerror(-rc));
        libevdev_free(evdev);
        udev_unref(udev);
        return EXIT_FAILURE;
    }

    /*
     * Event loop: wait for an F13 key press on the FooBoardRGB device.
     * When detected, simulate Ctrl+T via the uinput device.
     */
    while (1) {
        struct input_event ev;
        rc = libevdev_next_event(evdev, LIBEVDEV_READ_FLAG_NORMAL, &ev);
        if (rc == 0) {
            /* Process key events only from our target device */
            if (ev.type == EV_KEY && ev.code == KEY_F13 && ev.value == 1) {
                printf("F13 pressed on %s: triggering Ctrl+T\n", TARGET_DEVICE_NAME);
                /* Inject Ctrl+T key sequence */
                /* Press Ctrl */
                libevdev_uinput_write_event(uinput_dev, EV_KEY, KEY_LEFTCTRL, 1);
                /* Press T */
                libevdev_uinput_write_event(uinput_dev, EV_KEY, KEY_T, 1);
                libevdev_uinput_write_event(uinput_dev, EV_SYN, SYN_REPORT, 0);
                /* Release T */
                libevdev_uinput_write_event(uinput_dev, EV_KEY, KEY_T, 0);
                /* Release Ctrl */
                libevdev_uinput_write_event(uinput_dev, EV_KEY, KEY_LEFTCTRL, 0);
                libevdev_uinput_write_event(uinput_dev, EV_SYN, SYN_REPORT, 0);
            }
        } else if (rc == -EAGAIN) {
            /* No events available; pause briefly */
            usleep(15000);
        } else {
            fprintf(stderr, "Error reading event: %s\n", strerror(-rc));
        }
    }

    /* Cleanup resources (this point is never reached in this infinite loop) */
    libevdev_uinput_destroy(uinput_dev);
    libevdev_free(evdev);
    udev_unref(udev);
    return EXIT_SUCCESS;
}
```





### Github Copilot:

```c
#include <libudev.h>
#include <libevdev/libevdev.h>
#include <libevdev/libevdev-uinput.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>

// Function to find the event node for the given keyboard name
char *find_keyboard_event_node(const char *keyboard_name) {
    struct udev *udev = udev_new();
    if (!udev) {
        fprintf(stderr, "Failed to create udev context\n");
        return NULL;
    }

    struct udev_enumerate *enumerate = udev_enumerate_new(udev);
    if (!enumerate) {
        fprintf(stderr, "Failed to create udev enumerate object\n");
        udev_unref(udev);
        return NULL;
    }

    udev_enumerate_add_match_subsystem(enumerate, "input");
    udev_enumerate_scan_devices(enumerate);

    struct udev_list_entry *devices = udev_enumerate_get_list_entry(enumerate);
    struct udev_list_entry *entry;

    char *found_node = NULL;

    udev_list_entry_foreach(entry, devices) {
        const char *syspath = udev_list_entry_get_name(entry);
        struct udev_device *device = udev_device_new_from_syspath(udev, syspath);

        const char *devnode = udev_device_get_devnode(device);
        const char *dev_name = udev_device_get_property_value(device, "NAME");

        if (dev_name && strstr(dev_name, keyboard_name)) {
            found_node = strdup(devnode);
            udev_device_unref(device);
            break;
        }

        udev_device_unref(device);
    }

    udev_enumerate_unref(enumerate);
    udev_unref(udev);

    return found_node;
}

// Function to send Ctrl + T using uinput
void send_ctrl_t(struct libevdev_uinput *uinput_dev) {
    libevdev_uinput_write_event(uinput_dev, EV_KEY, KEY_LEFTCTRL, 1); // Press Ctrl
    libevdev_uinput_write_event(uinput_dev, EV_KEY, KEY_T, 1);        // Press T
    libevdev_uinput_write_event(uinput_dev, EV_SYN, SYN_REPORT, 0);   // Sync

    libevdev_uinput_write_event(uinput_dev, EV_KEY, KEY_T, 0);        // Release T
    libevdev_uinput_write_event(uinput_dev, EV_KEY, KEY_LEFTCTRL, 0); // Release Ctrl
    libevdev_uinput_write_event(uinput_dev, EV_SYN, SYN_REPORT, 0);   // Sync
}

int main() {
    const char *keyboard_name = "FooBoardRGB";
    char *event_node = find_keyboard_event_node(keyboard_name);

    if (!event_node) {
        fprintf(stderr, "Keyboard '%s' not found\n", keyboard_name);
        return EXIT_FAILURE;
    }

    printf("Found keyboard '%s' at %s\n", keyboard_name, event_node);

    // Open the event node for reading
    int fd = open(event_node, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        perror("Failed to open event node");
        free(event_node);
        return EXIT_FAILURE;
    }

    struct libevdev *dev = NULL;
    if (libevdev_new_from_fd(fd, &dev) < 0) {
        fprintf(stderr, "Failed to initialize libevdev for %s\n", event_node);
        close(fd);
        free(event_node);
        return EXIT_FAILURE;
    }

    printf("Listening for F13 key presses on '%s'...\n", keyboard_name);

    // Create a virtual device for sending Ctrl + T
    struct libevdev *uinput_dev = libevdev_new();
    libevdev_set_name(uinput_dev, "Virtual Keyboard");
    libevdev_enable_event_type(uinput_dev, EV_KEY);
    libevdev_enable_event_code(uinput_dev, EV_KEY, KEY_LEFTCTRL, NULL);
    libevdev_enable_event_code(uinput_dev, EV_KEY, KEY_T, NULL);

    struct libevdev_uinput *uinput;
    if (libevdev_uinput_create_from_device(uinput_dev, LIBEVDEV_UINPUT_OPEN_MANAGED, &uinput) < 0) {
        fprintf(stderr, "Failed to create uinput device\n");
        libevdev_free(uinput_dev);
        libevdev_free(dev);
        close(fd);
        free(event_node);
        return EXIT_FAILURE;
    }

    // Main event listening loop
    struct input_event ev;
    while (1) {
        int rc = libevdev_next_event(dev, LIBEVDEV_READ_FLAG_NORMAL, &ev);
        if (rc == LIBEVDEV_READ_STATUS_SUCCESS) {
            if (ev.type == EV_KEY && ev.code == KEY_F13 && ev.value == 1) { // F13 key press
                printf("F13 key pressed on '%s'\n", keyboard_name);
                send_ctrl_t(uinput); // Send Ctrl + T
            }
        } else if (rc == -EAGAIN) {
            // No new events, continue
            continue;
        } else {
            perror("Error reading event");
            break;
        }
    }

    // Cleanup
    libevdev_uinput_destroy(uinput);
    libevdev_free(uinput_dev);
    libevdev_free(dev);
    close(fd);
    free(event_node);

    return EXIT_SUCCESS;
}
```
