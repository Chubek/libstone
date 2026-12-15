# USB native host (`mulib-usb-host.h`)

Define `MULIB_IMPL_USB` and `MULIB_IMPL_USB_HOST` once (or link the corresponding
implementation TUs). Linux uses the kernel usbfs ioctls and Win32 uses the
Microsoft OS WinUSB DLL, loaded from System32 at runtime. No libusb or vendor
library is required. Windows requires a modern Windows SDK with WinUSB headers
and Windows 8+ (or a compatible updated system) at runtime. It is not a driver.

1. Enumerate paths using `mulib-usb-discovery.h`, or obtain a path from the OS.
2. Call `mulib_usb_host_open(&h, path, -1)`. Linux path: `/dev/bus/usb/001/005`.
   Windows: a UTF-8 device interface path from SetupAPI. Use associated-interface
   index 0..255 to select a WinUSB associated interface; this is **not** the USB
   bInterfaceNumber. Linux only accepts -1.
3. Obtain a borrowed `mulib_usb_transport` with `mulib_usb_host_transport(h)`.
   Query descriptors and determine the desired interface/endpoint addresses.
4. Claim that USB interface number with `mulib_usb_host_claim`. Linux performs
   the kernel claim. Windows checks the selected interface number and records
   ownership of the session; WinUSB owns OS-level access.
5. Transfer through `mulib_usb_control` and `mulib_usb_transfer`; select alternate
   settings with `mulib_usb_host_alt`, reset halted endpoints with clear_halt.
6. Release and close. A transport is invalid after the host closes.

Linux supports synchronous control and bulk/interrupt endpoint I/O. It does not
unbind drivers or reset/reconfigure devices automatically. Access depends on
permissions and interface availability. Do not detach a storage or input driver
in use. The Windows device interface must already be bound to WinUSB; normal
HID, storage, and CDC devices often use their class drivers instead. Windows uses
one overlapped I/O operation at a time; a timeout requests cancellation and
waits for completion before returning. Driver cancellation may take longer than
the requested timeout. Windows error codes are not always sufficient to
identify endpoint STALL; generic failures are reported as I/O errors.

No native raw host backend for macOS/BSD, asynchronous queue, hotplug monitor,
USB isochronous transfer, host-controller driver, USB gadget stack, or automatic
configuration selection is supplied. The portable transport supports custom
backends. For OS-managed serial-class devices use `mulib-usb-serial.h`.

The Linux implementation and failure paths were compiled/tested without real
USB hardware. Windows implementation is source-only here, not compiled or
hardware-tested. The last OS error is available on an open handle, not after a
failed open. No concurrent access, close during transfers, or signal-handler use.

Reference: https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/using-winusb-api-to-communicate-with-a-usb-device
