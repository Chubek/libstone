Here's a clear breakdown of how `interception-tools` works, and how remapping happens from low-level input to new behavior:

---

### 🧠 Concept: Filter Input Events

The core idea is:

> Intercept raw keyboard events **before** they reach the OS, **transform** them, and **reinject** them as if they were typed by a new virtual keyboard.

---

### 🧩 Components in the pipeline:

1. **`intercept`**
   Reads events directly from a physical input device (`/dev/input/eventX`).

2. **Plugin (e.g. `caps2esc`, `dual-function-keys`)**
   Transforms the events – e.g., remap CapsLock to Escape.

3. **`uinput`**
   Sends the modified events back into the Linux input system as a **new virtual input device**.

---

### 🛠️ Tool that ties this all together:

* **`udevmon`**
  A daemon that:

  * Watches for new input devices (like a keyboard),
  * Launches the above pipeline:
    `intercept | plugin | uinput`.

---

### 🔁 Flow: What happens when you press a key?

1. You press a key on your **physical keyboard**.
2. `intercept` reads the event from the raw `/dev/input/eventX`.
3. The plugin sees the event and **modifies it**.
4. `uinput` injects the result as if a **virtual keyboard** typed it.
5. The OS and apps (like Neovim, Fish, Tmux) only see the **remapped output**.

The original keyboard input is effectively filtered and replaced.

---

### 🖼️ Diagram

```
[ Physical Keyboard ]
         ↓
    /dev/input/eventX
         ↓
     intercept
         ↓
   [ remap plugin ]
         ↓
       uinput
         ↓
[ Virtual Keyboard ]
         ↓
       OS / Apps
```

---

### 🔍 Why this works well:

* **Device-specific**: Can target only a single keyboard.
* **Low-level**: Works even in TTYs, early boot, all apps.
* **Flexible**: You can write your own plugins (C/stdin/out).

---

Let me know if you want a **minimal working setup** (e.g., remap `F13` to `Ctrl+A` on a secondary keypad only).
