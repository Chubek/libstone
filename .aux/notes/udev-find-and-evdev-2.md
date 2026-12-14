Here’s how you can open the event file descriptor (e.g. `/dev/input/event6`) using **libudev**, given only a keyboard name like `"foo-x-bar-Keyboard"`:

---

## 🔍 Step 1: Initialize udev and enumerate keyboards

```c
struct udev *udev = udev_new();
struct udev_enumerate *enum = udev_enumerate_new(udev);
udev_enumerate_add_match_property(enum, "ID_INPUT_KEYBOARD", "1");
udev_enumerate_scan_devices(enum);
```

This finds all keyboard-like input devices ([gist.github.com][1]).

---

## 🧩 Step 2: Filter by keyboard “name”

For each `udev_device`, inspect the `DEVLINKS` or `ID_MODEL`/`ID_MODEL_FROM_DATABASE` property:

```c
const char *links = udev_device_get_property_value(dev, "DEVLINKS");
if (links && strstr(links, "foo-x-bar-Keyboard")) {
// match found
}
```

Most keyboards create symlinks like `…/foo‑x‑bar‑Keyboard‑event‑kbd` under `/dev/input/by-id` ([github.com][2]).

---

## 📌 Step 3: Get the actual `/dev/input/event*` node

Once matched:

```c
const char *devnode = udev_device_get_devnode(dev);
```

This returns `/dev/input/eventX` for your keyboard.

---

## ⚠️ Step 4: Open the device

```c
int fd = open(devnode, O_RDONLY | O_NONBLOCK);
```

Now `fd` corresponds to your keyboard’s event stream. You can read from it or pass it to `libevdev`.

---

## ✅ Complete C code sketch

```c
struct udev *u = udev_new();
struct udev_enumerate *e = udev_enumerate_new(u);
udev_enumerate_add_match_property(e, "ID_INPUT_KEYBOARD", "1");
udev_enumerate_scan_devices(e);

struct udev_list_entry *it;
udev_list_entry_foreach(it, udev_enumerate_get_list_entry(e)) {
struct udev_device *d = udev_device_new_from_syspath(u, udev_list_entry_get_name(it));
const char *links = udev_device_get_property_value(d, "DEVLINKS");
if (links && strstr(links, "foo-x-bar-Keyboard")) {
const char *devnode = udev_device_get_devnode(d);
printf("Opening %s\n", devnode);
int fd = open(devnode, O_RDONLY | O_NONBLOCK);
// use fd
}
udev_device_unref(d);
}
udev_enumerate_unref(e);
udev_unref(u);
```

---

### 🧠 Why this works

* `ID_INPUT_KEYBOARD=1` ensures you're only scanning keyboards ([gist.github.com][1], [stackoverflow.com][3]).
* Matching `DEVLINKS` finds the by-id symlink containing your target name.
* `udev_device_get_devnode()` gives the real event node to open.

---

Let me know if you'd like a version accepting the name at runtime or integrating with `libevdev`!

[1]: https://gist.github.com/mmn80/4337126?utm_source=chatgpt.com "Uses libudev to detect all keyboard input event devices ... - GitHub Gist"
[2]: https://github.com/PixlOne/logiops/issues/166?utm_source=chatgpt.com "No virtual keyboard · Issue #166 · PixlOne/logiops - GitHub"
[3]: https://stackoverflow.com/questions/23092855/how-to-generate-keyboard-input-using-libevdev-in-c?utm_source=chatgpt.com "How to Generate Keyboard Input Using libevdev in C - Stack Overflow"
