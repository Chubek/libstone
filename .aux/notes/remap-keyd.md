You *can* use `xdotool` + `xbindkeys` to remap **Ctrl + T → F13**, but that applies **globally**—it won’t restrict to “FooBoard”.

---

### 🔧 Method: `xdotool` + `xbindkeys`

Install and use a minimal `.xbindkeysrc`:

```bash
# install these if missing
:contentReference[oaicite:2]{index=2}
:contentReference[oaicite:3]{index=3}
```

Edit `~/.xbindkeysrc` to include:

```
:contentReference[oaicite:4]{index=4}
Control + t
```

Then launch:

```bash
xbindkeys
# or reload:
:contentReference[oaicite:5]{index=5}
```

Now pressing **Ctrl+T** anywhere will produce F13 ✨ ([unix.stackexchange.com][1], [superuser.com][2], [wiki.archlinux.org][3]).

❗ But there’s **no device filtering** here—*all* keyboards trigger this.

---

### 🎯 Device-specific filtering

To restrict mapping to only `FooBoard`, you’ll need to intercept its input events directly (outside X), then emit F13 globally. Two main approaches:

#### 1. **`keyd` daemon** (system-wide, device-specific)

* Lightweight, can filter by keyboard name.
* You’d write a config mapping `Ctrl+t → F13` *only* on `FooBoard`.
* The tool author explicitly designed it for device-specific remapping ([unix.stackexchange.com][4]).

#### 2. **Custom evdev bridge script** (Python/C)

* Open `/dev/input/eventX` for your device.
* Grab events (use `EVIOCGRAB`).
* On detecting Ctrl‑T, suppress them and use `xdotool key --clearmodifiers F13`.
* All other events are passed back to the system.

This requires scripting plus the ability to read and grab input events—with root or udev privileges.

---

### ✅ Summary Table

| Strategy                      | Device-specific? | Complexity  |
| ----------------------------- | ---------------- | ----------- |
| `xbindkeys + xdotool`         | ❌ (global only)  | Low         |
| `keyd`                        | ✅                | Low–Medium  |
| evdev bridge via `/dev/input` | ✅                | Medium–High |

---

### 📌 Recommendation

For your case—mapping **Ctrl+T on “FooBoard” only → F13 system-wide**—the easiest is **`keyd`**:

1. Install keyd (`sudo apt install keyd` or GitHub).
2. In `/etc/keyd/foo.conf`, define:

```
[FooBoard]
ctrl+t = f13
```
3. Enable and restart `keyd` service:

```bash
sudo systemctl enable --now keyd
```

It works reliably across Wayland or X, and won’t affect other keyboards ([unix.stackexchange.com][4], [reddit.com][5]).

Let me know if you'd like help writing the evdev script or a proper `keyd` config!

[1]: https://unix.stackexchange.com/questions/415312/is-it-possible-to-remap-ctrl-i-to-be-f8?utm_source=chatgpt.com "Is it possible to remap <Ctrl + i> to be <F8>?"
[2]: https://superuser.com/questions/1687412/remapping-keyboard-combination-to-home-end-on-linux?utm_source=chatgpt.com "Remapping keyboard combination to Home/End on linux - Super User"
[3]: https://wiki.archlinux.org/title/Xbindkeys?utm_source=chatgpt.com "Xbindkeys - ArchWiki"
[4]: https://unix.stackexchange.com/questions/535853/how-to-remap-keys-only-for-a-particular-keyboard-in-linux?utm_source=chatgpt.com "xinput - How to remap keys only for a particular keyboard in Linux?"
[5]: https://www.reddit.com/r/linux/comments/105ocez/if_you_want_to_remap_your_keyboard_keys_or_mouse/?utm_source=chatgpt.com "If you want to remap your keyboard keys or mouse buttons ... - Reddit"
