# USB serial (`mulib-usb-serial.h`)

Define `MULIB_IMPL_USB_SERIAL` once. Uses OS-managed serial ports with Win32 COM
or POSIX termios/poll (Linux, macOS and BSD targets). It does not implement a
chip-specific USB protocol or install a driver. Works with any driver that
exposes a compatible serial port, e.g. CDC ACM, FTDI, CP210x, CH340.

Open UTF-8 device path at a specified baud, configured 8N1 with software and
available hardware flow control disabled. Windows asserts DTR and RTS; opening
some boards may reset them. POSIX uses supported standard baud constants
(9600/19200/38400/57600/115200 and optional 230400/460800). Previous serial
settings are restored best-effort on close. Caller must serialize access; port
settings affect other users of that port. Windows requests exclusive access.

Read/write report partial counts; loop at the application layer if exact I/O
is needed. Positive timeout is per operation, zero is immediate poll on POSIX
or immediate read on Windows; zero-timeout Windows writes are rejected. No
packet framing, USB discovery-to-COM association, parity changes, arbitrary
baud extension, or asynchronous queues. Linux pseudo-terminal loopback is
verified; Windows/macOS/BSD have not been independently built or tested here.
