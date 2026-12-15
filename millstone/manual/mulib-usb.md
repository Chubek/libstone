# USB core (`mulib-usb.h`)

Portable C11 USB setup packet, descriptor and transport primitives. Define
`MULIB_IMPL_USB` in one translation unit. All statuses are zero on success or
negative `mulib_usb_status` values, except the iterator (1 item, 0 end, negative
error). No packed-struct casts, OS dependencies, or third-party code.

- `mulib_usb_setup_pack/unpack`: 8-byte USB request header in wire byte order.
- `mulib_usb_device_parse`: 18-byte standard device descriptor.
- `mulib_usb_config`, `mulib_usb_next`: validate configuration bounds and iterate
  length-delimited descriptors, including class-specific records. This is
  structural validation, not a complete USB specification conformance validator.
- `mulib_usb_interface_parse`, `mulib_usb_endpoint_parse`: standard descriptors.
- `mulib_usb_string`: strict UTF-16LE surrogate handling, UTF-8 output. Use the
  returned length (USB strings can contain NUL); index zero is a LANGID table,
  not text. Caller supplies storage and retains input while views are in use.
- `mulib_usb_control`, `mulib_usb_transfer`, `mulib_usb_clear_halt`: validated
  synchronous transport dispatch. No implicit retries. Short transfers are
  reported through `actual`. On failure the transfer buffer may be modified;
  the reported byte count is zero. Control length is restricted to 16 bits.
- `mulib_usb_get_descriptor`: standard device-recipient GET_DESCRIPTOR.
  For interface-specific descriptors construct the setup request explicitly.

Transport callbacks borrow the buffer for the duration of a call; no callback
may retain it. Timeout is in milliseconds (zero means no deadline for native
host transports). The caller must serialize use of each context, including
close. A custom backend can implement the three callbacks on other operating
systems or embedded hosts; no OS-specific handle appears in the protocol API.

Compile: `cc -std=c11 -Ikernels tests/test_usb.c -o /tmp/test-usb`.
