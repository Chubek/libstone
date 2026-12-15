# USB HID (`mulib-usb-hid.h`)

Define `MULIB_IMPL_USB` and `MULIB_IMPL_USB_HID` once. Parses HID short items,
skips length-checked long items, tracks report size/count/ID, global PUSH/POP
and collection balance, and accumulates input, output and feature report bits
per ID. `mulib_hid_report_size` gives wire size including the report ID prefix
when present. `mulib_hid_read_bits`/`write_bits` extract/insert unsigned fields
of 1..32 bits with HID LSB-first indexing; callers choose whether the buffer
includes an ID prefix and interpret signed values themselves. No complete usage
page/usage tree, logical range mapping, OS HID driver, or descriptor generator.

GET_REPORT, SET_REPORT, SET_IDLE and SET_PROTOCOL use standard class control
requests through the transport. Interrupt reports use `mulib_usb_transfer`.
The caller selects the interface and supplies correctly sized wire reports.
For devices bound to hidraw or Windows HID drivers, a separate native adapter
would be required; raw WinUSB cannot open arbitrary OS-owned HID interfaces.
