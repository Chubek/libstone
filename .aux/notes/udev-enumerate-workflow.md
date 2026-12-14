The `libudev` enumeration workflow follows a clear pattern for discovering and filtering devices in the system. Here's how these functions work together in a typical workflow:

## 1. Initialization Phase

**Create the enumerator:**
```c
struct udev_enumerate *enumerate = udev_enumerate_new(udev);
```
- `udev_enumerate_new()` creates a new enumeration context
- `udev_enumerate_ref()` increases reference count (for shared ownership)
- `udev_enumerate_unref()` decreases reference count and cleans up when done

## 2. Filter Configuration Phase

This is where you specify what devices you're interested in using various matching functions:

**Positive matching (include devices that match):**
- `udev_enumerate_add_match_subsystem()` - match specific subsystems (e.g., "block", "net")
- `udev_enumerate_add_match_property()` - match devices with specific properties
- `udev_enumerate_add_match_sysattr()` - match based on sysfs attributes
- `udev_enumerate_add_match_sysname()` - match by device name pattern
- `udev_enumerate_add_match_tag()` - match devices with specific tags
- `udev_enumerate_add_match_parent()` - match devices with a specific parent
- `udev_enumerate_add_match_is_initialized()` - only include fully initialized devices

**Negative matching (exclude devices that match):**
- `udev_enumerate_add_nomatch_subsystem()` - exclude specific subsystems
- `udev_enumerate_add_nomatch_sysattr()` - exclude based on sysfs attributes

**Manual path addition:**
- `udev_enumerate_add_syspath()` - manually add specific device paths to the enumeration

## 3. Execution Phase

**Perform the scan:**
```c
udev_enumerate_scan_devices(enumerate);        // Scan for devices
udev_enumerate_scan_subsystems(enumerate);     // Scan for subsystems
```

## 4. Results Retrieval Phase

**Get the results:**
```c
struct udev_list_entry *devices = udev_enumerate_get_list_entry(enumerate);
```
- `udev_enumerate_get_list_entry()` returns the first entry in a linked list of matching devices
- `udev_enumerate_get_udev()` retrieves the udev context associated with the enumerator

## Complete Workflow Example

```c
struct udev *udev = udev_new();
struct udev_enumerate *enumerate = udev_enumerate_new(udev);

// Configure filters
udev_enumerate_add_match_subsystem(enumerate, "block");
udev_enumerate_add_match_is_initialized(enumerate);
udev_enumerate_add_nomatch_sysattr(enumerate, "ro", "1");

// Execute scan
udev_enumerate_scan_devices(enumerate);

// Process results
struct udev_list_entry *devices = udev_enumerate_get_list_entry(enumerate);
struct udev_list_entry *entry;
udev_list_entry_foreach(entry, devices) {
const char *path = udev_list_entry_get_name(entry);
// Process each device...
}

// Cleanup
udev_enumerate_unref(enumerate);
udev_unref(udev);
```

The key insight is that libudev uses a builder pattern where you first configure all your filtering criteria, then execute the scan, and finally iterate through the results. The matching functions are cumulative - devices must satisfy all the positive matches and none of the negative matches to be included in the results