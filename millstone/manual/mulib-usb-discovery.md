# USB discovery (`mulib-usb-discovery.h`)

Define `MULIB_IMPL_USB_DISCOVERY` once. `mulib_usb_discover` enumerates Linux
usbfs paths `/dev/bus/usb/BBB/DDD`, or present Windows device interface paths
for a caller-provided interface class GUID. The latter must match the installed
WinUSB driver/device interface registration; a generic USB interface GUID does
not imply WinUSB access. `mulib_usb_guid_parse` accepts canonical GUID syntax
with optional braces, platform independently. Windows uses the system SetupAPI
DLL dynamically, not an external dependency. Paths are UTF-8; the callback may
copy but must not retain the pointer. Returning zero stops successfully; the
count includes the final visited item. Enumeration order is unspecified and
hot unplug can invalidate paths. Linux absence of usbfs yields an empty list;
unsupported OSes return `MULIB_USB_UNSUPPORTED`. No device identity metadata is
inferred from a path; open a device and fetch its descriptor to get VID/PID.
