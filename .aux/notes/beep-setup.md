Perfect — you’re referring to the official setup instructions from the `beep.txt` you provided (the file bundled with the source tarball or `/usr/share/doc/beep/`).  
Let’s go through each step the **right way**, with zero missing detail.

---

## 🎯 Objective

Give your regular user enough permission to access the hardware PC speaker (via `/dev/input/by-path/platform-pcspkr-event-spkr`) **without sudo or setuid root**, but still safely.

---

## Step 1. Verify the target device

First make sure the hardware interface exists.

```bash
ls -l /dev/input/by-path/platform-pcspkr-event-spkr
```

If it doesn’t exist, load the driver:

```bash
sudo modprobe pcspkr
```

Check again until you see something like:

```
crw-r-----+ 1 root input 13,84 /dev/input/by-path/platform-pcspkr-event-spkr
```

That `input` group ownership is what blocks non-root users today.

---

## Step 2. Create a dedicated group for beeping

Instead of root or `input`, define your own group.

On Debian/Ubuntu:
```bash
sudo addgroup --system beep
```

On Fedora/Arch:
```bash
sudo groupadd --system beep
```

---

## Step 3. Add your user to that group

Assuming your username is `chubak`:

```bash
sudo usermod -a -G beep chubak
```

**Important:** You must *logout completely* and log back in (or reboot) for group changes to propagate to all PAM sessions, `tmux`, and system‑user daemons.

Check:
```bash
id
```
You should see something like:
```
uid=1000(chubak) gid=1000(chubak) groups=1000(chubak),942(beep)
```

---

## Step 4. Install udev rule

Now give the **`beep`** group write access to the device when `pcspkr.ko` loads.

The file should be named:

```
/etc/udev/rules.d/90-pcspkr-beep.rules
```

Create it (sudo edit):

```bash
sudo nano /etc/udev/rules.d/90-pcspkr-beep.rules
```

and put **one** of the below options in there.

---

### Option A (preferred, clean ACL‑based rule)
```udev
# Add write access to the PC speaker for the "beep" group
ACTION=="add", SUBSYSTEM=="input", ATTRS{name}=="PC Speaker", \
ENV{DEVNAME}!="", RUN+="/usr/bin/setfacl -m g:beep:w '$env{DEVNAME}'"
```

Requires the `acl` package:
```bash
sudo apt install acl
# or
sudo pacman -S acl
```

This doesn’t change owner/group of the device — it simply grants the `beep` group write access.

---

### Option B (simple non‑ACL rule)
```udev
# Give write access to the PC speaker only to the "beep" group
ACTION=="add", SUBSYSTEM=="input", ATTRS{name}=="PC Speaker", \
ENV{DEVNAME}!="", GROUP="beep", MODE="0620"
```

This replaces the device’s group ownership from `input` to `beep`.

---

## Step 5. Reload the rule

```bash
sudo udevadm control --reload-rules
sudo modprobe -r pcspkr; sleep 2; sudo modprobe pcspkr
```

This removes and re-adds the device so the rule triggers.

Verify:

```bash
ls -lH /dev/input/by-path/platform-pcspkr-event-spkr
```

If you used Option B, expect:
```
crw-rw----. 1 root beep 13,84 ...
```

If you used Option A (ACL):
```bash
getfacl /dev/input/by-path/platform-pcspkr-event-spkr
```
You should see a line like:
```
group:beep:-w-
```

---

## Step 6. Test!

Log back in as your normal user and run:

```bash
beep -f 440 -l 200 -r 3
```

or a short melody:
```bash
beep -f 220 -n -f 275 -n -f 330 -n -f 440 -n -f 550 -n -f 660 -n -f 880
```

If you get sound — 🎉 done!

---

## Step 7. Security sanity check

Avoid these two (explicitly listed in your doc):

- ❌ Do **not** add users to the `input` group.  
  That would grant keyboard/mouse raw access, which is a security hazard.

- ❌ Do **not** make `beep` setuid‑root or run via `sudo`.  
  Vulnerabilities in older versions used that model (CVE‑2018‑0492, CVE‑2018‑1000532).

Your rule + `beep` group = safe way.

---

## 🧾 TL;DR Summary

```bash
sudo modprobe pcspkr
sudo groupadd --system beep
sudo usermod -a -G beep $USER
sudo nano /etc/udev/rules.d/90-pcspkr-beep.rules    # insert rule from above
sudo udevadm control --reload-rules
sudo modprobe -r pcspkr; sudo modprobe pcspkr
beep
```

That’s it — you now have hardware‑side `beep` without sudo, without crazy perms, using the canonical udev approach outlined in your manpage.