Great! Writing your own **Media Transfer Protocol (MTP)** implementation is a deep, rewarding systems-level task. If you’re avoiding `libmtp`, that means you're going to manually:

* Discover the MTP device over USB.
* Send MTP **container-based commands** (USB bulk transfer).
* Handle the **state machine**, **object model**, and **data containers**.

Let’s walk through how to do that.

---

## 🧱 Overview: How MTP Works Internally

### 🧾 MTP is layered on top of USB:

* **USB interface class**: Still Image (0x06) / subclass: Still Image Capture (0x01)
* **Transport**: USB Bulk transfers (Bulk-Only Transport)

### 🧃 Every transaction uses:

```text
[MTP Container Header]
[Payload (Optional)]
```

* Container header:

```c
typedef struct {
  uint32_t length;
  uint16_t type;      // e.g. Command Block, Data Block, Response Block
  uint16_t code;      // OperationCode or ResponseCode
  uint32_t transaction_id;
  uint32_t params[5]; // Optional, max 5 params
} MtpContainer;
```

Types:

* 0x0001 — Command
* 0x0002 — Data
* 0x0003 — Response
* 0x0004 — Event

---

## 🛠️ Step-by-Step: Raw MTP File Send

### 🔌 1. Detect the Device via `libusb`

Start with [libusb](https://libusb.info/) — you need it for USB I/O.

```bash
sudo apt install libusb-1.0-0-dev
```

Then enumerate USB devices, looking for:

* `InterfaceClass` = 0x06 (Still Image)
* or use Vendor ID / Product ID of known Android device

```c
libusb_get_device_list(ctx, &list);
// Loop through devices and match class/interface
```

Open the device:

```c
libusb_open(device, &handle);
```

Claim interface:

```c
libusb_claim_interface(handle, interface_number);
```

### 📤 2. Send Operation Request (e.g., `SendObjectInfo`)

Operation code for `SendObjectInfo` is `0x100C`.

Prepare header:

```c
MtpContainer header = {
  .length = ...,       // Total length of header + params
  .type = 0x0001,      // Command Block
  .code = 0x100C,      // SendObjectInfo
  .transaction_id = 0x00000001,
  .params = { storage_id, parent_handle, object_format }
};
```

Send over **bulk-out endpoint**:

```c
libusb_bulk_transfer(handle, BULK_OUT_EP, (uint8_t *)&header, len, &transferred, 0);
```

---

### 📥 3. Send Data Payload

Send the **ObjectInfo structure**, followed by a second operation (`SendObject`, 0x100D) and the raw file data.

* First, you send metadata (ObjectInfo dataset, structured binary)
* Then you send the raw file content

Each requires:

* Command Container
* Then Data Container

You must send `SendObjectInfo`, wait for a response, then send `SendObject`.

---

### 🧾 4. Receive Response

Use **bulk-in endpoint** to receive a response block:

```c
libusb_bulk_transfer(handle, BULK_IN_EP, response_buf, sizeof(response_buf), &transferred, 0);
```

Check the `.code` field for result (should be `0x2001` for OK).

---

## 📤 Summary: What You Must Implement

| Component          | Role                                                                                       |
| ------------------ | ------------------------------------------------------------------------------------------ |
| libusb setup       | Device discovery, claim interface                                                          |
| MTP container      | Marshal/unmarshal MTP commands and responses                                               |
| Transaction IDs    | Maintain unique IDs for each transfer                                                      |
| ObjectInfo dataset | Serialize metadata for file (name, size, format, etc.)                                     |
| Command ordering   | Proper call sequence: `OpenSession`, `GetStorageIDs`, `SendObjectInfo`, `SendObject`, etc. |
| State tracking     | MTP sessions, handles, IDs                                                                 |
| Data buffering     | USB bulk endpoints may be 512 or 1024 bytes per transfer                                   |

---

## 📚 References

* 📖 [USB-IF MTP Specification v1.1+](https://usb.org/document-library/media-transfer-protocol-v15)
* 📄 PTP/MTP operation codes: [http://www.usb.org/developers/devclass\_docs/MTP\_1.1.zip](http://www.usb.org/developers/devclass_docs/MTP_1.1.zip)
* 📂 Reverse-engineer with Wireshark + USBPcap (on Windows)

---

## ⚒️ Optional: Tools for Reverse Engineering

* `usbmon` + `wireshark` (Linux): sniff MTP session
* Windows + USBPcap: Record MTP when using Windows Explorer
* Android debug logging: `adb logcat` may show MTP daemon logs

---

Would you like a **minimal libusb-based C program** to open an MTP device and send a command like `GetDeviceInfo` or `SendObjectInfo`? Or do you want to implement a complete host stack step-by-step?
