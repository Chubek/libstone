# mulib-rfid

ISO C11, header-only; define `MULIB_IMPL_RFID` in one translation unit. Standard C headers only, no heap allocation or hardware-specific dependencies. The caller supplies complete byte frames or normalized bits, and any reader transport. Functions return 1 for valid/successful operations, 0 otherwise. Outputs unchanged on failure; buffers must not overlap. Fixed-size array arguments must point to the documented number of bytes.

- ISO 14443 CRC-A (initial 0x6363), CRC-B and ISO 15693 CRC (initial 0xffff, final complement); reflected polynomial 0x8408; little-endian wire CRC. UID assembly checks each BCC and SAK cascade bit, removes cascade tags, handles 4/7/10-byte UIDs. It does not run anticollision or verify SAK CRC itself.
- ISO 15693 high-data-rate, one-slot inventory request with optional UID mask (no AFI), and CRC-checked success response (DSFID + conventional most-significant-byte-first UID). No RF timing or collision resolution.
- EM4100 64-bit normalized-frame decoder checks nine header bits, ten row parity bits, four column parity bits and stop bit. No waveform decoding.
- EPC SGTIN-96 packing/unpacking, header 0x30, partitions 0–6, decimal field bounds and 38-bit serial. Numeric company/item fields must be zero-padded to the partition's prescribed decimal widths when rendered as text. No UHF radio control or tag programming.
- NFC NDEF nonchunked record reader/writer, short/long payload lengths, ID field, TNF and message boundary checks; Type 2/5 TLV discovery and well-known Text record view. Views borrow input memory. Parsing starts with offset=0; advance until offset==message length. Text helper returns encoding indicator and raw text bytes, not a Unicode transcoder. Chunked records and reserved TNFs are rejected. Not a complete NFC Forum tag stack.

RFID tags and readers need a physical RF front end (USB, UART, SPI or other supported hardware). This kernel neither controls a device nor authenticates tags; UID/CRC checks are not proof of authenticity. No external reader middleware is required by the codec.

`cc -std=c11 -Ikernels tests/test-ident-rfid.c -o /tmp/rfid && /tmp/rfid`
