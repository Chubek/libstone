When you compile your own firmware or RTOS for a device like the TP‑LINK TD‑W8151N or similar ADSL/wifi routers, there are two primary methods to load it onto the hardware: **via serial/TFTP (bootloader recovery)** or **via JTAG**. Here’s a detailed breakdown:

---

## 1. ⚡ Serial + TFTP Bootloader Method

Many routers use a bootloader (e.g., U-Boot or Broadcom CFE) that includes a network recovery mode:

1. **Open the router case** and locate the TTL serial console pins (commonly 3.3 V TX/RX/GND).

2. **Connect** them to a USB‑to‑TTL adapter (RX ↔ TX, TX ↔ RX, plus GND).

3. Use a terminal emulator (e.g., PuTTY, minicom) at **115200 baud**.

4. **Power on** the router, and interrupt the bootloader by pressing a key (e.g., “t” or “tpl”).

5. Use bootloader commands, such as:

```
setenv bootargs ...
tftpboot 0x81000000 your-firmware.bin
erase <flash-address> <size>
cp.b 0x81000000 <flash-address> <size>
```

This downloads via TFTP into RAM and writes it into flash. Examples exist for TD-W8970 and other routers ([hycrandom.wordpress.com][1], [router-mod.blogspot.com][2]).

6. **Reboot** into your new firmware.

---

## 2. 🧩 JTAG for Low-Level Flash Programming

When the bootloader is missing or corrupted—serial won't help—you can:

1. **Solder a JTAG header** onto the board’s test pads.
2. Connect a JTAG adapter (e.g., Bus Pirate, Segger J-Link).
3. Use JTAG tools to read/write flash or reprogram the bootloader directly ([turecki.net][3]).
4. Use this as a rescue method for bricked devices.

---

## ⚙️ Boot Process Recap

* **Bootloader** initializes CPUs, RAM, and peripherals, then loads kernel/RTOS from flash or TFTP .
* If you replace the entire firmware image, the bootloader still points to your code.
* **configure bootloader** environment variables (e.g., flash offsets, kernel entry point) before writing new images.

---

## ✅ Summary Table

| Method            | When to Use                             | Steps                                                                      |
| ----------------- | --------------------------------------- | -------------------------------------------------------------------------- |
| **Serial + TFTP** | Bootloader intact, you can interrupt it | Connect TTL, TFTP server, interrupt bootloader, flash new image into flash |
| **JTAG**          | Bootloader missing or corrupted         | Connect JTAG, reprogram flash/bootloader directly                          |

---

### 🧠 Quick Tips

* Always **backup** existing firmware and bootloader via TFTP or JTAG.
* Set a **static IP** (e.g., 192.168.1.100) on your PC for TFTP communication ([en.wikipedia.org][4], [static.tp-link.com][5], [turecki.net][3]).
* Have **serial console** ready—you’ll need to monitor logs during flash.
* Practice on a **spare/low-cost unit**—bricking is always a risk.

---

Let me know if you'd like help preparing a `.bin` image, setting up the bootloader env, or walking through the TFTP flash commands in detail!

[1]: https://hycrandom.wordpress.com/2018/10/12/flash-openwrt-to-tp-link-td-w8970-using-serial/?utm_source=chatgpt.com "Flash OpenWrt to TP-Link TD-W8970 using serial"
[2]: https://router-mod.blogspot.com/2018/09/flashing-router-via-serial-port-this-is.html?utm_source=chatgpt.com "Flashing Router via Serial Port:: This is the Preferred way to flash ..."
[3]: https://turecki.net/node/27.html?utm_source=chatgpt.com "Flashing bricked TP-LINK AC1200 Archer C5 v1.20 using JTAG cable"
[4]: https://en.wikipedia.org/wiki/Bootloader_unlocking?utm_source=chatgpt.com "Bootloader unlocking"
[5]: https://static.tp-link.com/res/down/doc/TD-W8151N_V5_UG.pdf?utm_source=chatgpt.com "[PDF] TD-W8151N - 150Mbps Wireless N ADSL2+ Modem Router - TP-Link"
