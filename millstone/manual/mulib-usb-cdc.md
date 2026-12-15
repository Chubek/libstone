# USB CDC ACM (`mulib-usb-cdc.h`)

Define `MULIB_IMPL_USB` and `MULIB_IMPL_USB_CDC` once. Supports the seven-byte
line-coding structure, SET/GET_LINE_CODING, SET_CONTROL_LINE_STATE (DTR/RTS),
SEND_BREAK, and SERIAL_STATE notification parsing. Stop values: 0=1 bit,
1=1.5 bits, 2=2 bits. Parity: 0 none, 1 odd, 2 even, 3 mark, 4 space. Supply
communication-interface number, not data-interface number. Bulk data endpoints
are used through `mulib_usb_transfer`. Class-specific interface association and
endpoint discovery remain caller responsibilities. Does not implement CDC ECM,
NCM, MBIM or proprietary USB-to-UART chip control protocols. For devices whose
kernel serial driver is active use `mulib-usb-serial.h` instead.
