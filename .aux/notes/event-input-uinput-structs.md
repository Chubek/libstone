### `struct input_event`

Defined in `<linux/input.h>`, this structure represents a **single event** from an input device (keyboard, mouse, etc.).

```c
struct input_event {
struct timeval time; // Timestamp
__u16 type;          // Event type (e.g., EV_KEY, EV_REL)
__u16 code;          // Event code (e.g., KEY_A, REL_X)
__s32 value;         // Event value (e.g., press=1, release=0)
};
```

* **type**:

* `EV_KEY` — key press/release
* `EV_REL` — relative movement (e.g., mouse)
* `EV_ABS` — absolute position (e.g., touchscreens)
* `EV_SYN` — synchronization event

* **code**:

* If `type == EV_KEY`: `KEY_A`, `KEY_LEFTCTRL`, etc.
* If `type == EV_REL`: `REL_X`, `REL_Y`, etc.

* **value**:

* For `EV_KEY`: `1` = press, `0` = release, `2` = hold (autorepeat)
* For others: semantics vary

---

### `struct uinput_user_dev`

Defined in `<linux/uinput.h>`, used to **describe a virtual input device** being created via `/dev/uinput`.

```c
struct uinput_user_dev {
char name[UINPUT_MAX_NAME_SIZE]; // Device name
struct input_id id;              // Device identification
int ff_effects_max;              // Force feedback (optional)
int absmax[ABS_CNT];             // Absolute axis range (optional)
int absmin[ABS_CNT];
int absfuzz[ABS_CNT];
int absflat[ABS_CNT];
};
```

* `name`: visible in `/proc/bus/input/devices`, `evtest`, etc.

* `id`: hardware ID struct:

```c
struct input_id {
__u16 bustype;   // e.g. BUS_USB
__u16 vendor;
__u16 product;
__u16 version;
};
```

* `abs*[]`: used only for touchpads, joysticks, etc.

You write this to `/dev/uinput` after configuring supported event types and keys. Then call `UI_DEV_CREATE` ioctl to finalize device creation.

---

Would you like to see how both structures are used together in a simplified example?
