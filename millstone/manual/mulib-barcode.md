# mulib-barcode

ISO C11, no external dependencies. Define `MULIB_IMPL_BARCODE` in one translation unit. All storage is caller-owned; functions return 1 on success, 0 on invalid input or insufficient capacity (check_digit returns -1 for invalid input). Encode/decode leave output and written unchanged on failure. Buffers must not overlap. Modules are one byte per ideal module, 1 black, 0 white, left to right, without quiet zones. `mulib_barcode_raster` writes grayscale rows with caller-defined scale and quiet zones; use appropriate quiet zones for the symbology/printing process.

Supported: EAN-8, EAN-13, UPC-A with check-digit validation or generation; basic Code 39 (no optional Mod 43 checksum, narrow:wide 1:2); Code 128 fixed B (ASCII 32–127) or C (digit pairs), modulo-103 checksum. No Code 128 switching, GS1 FNC sequences, UPC-E, image detection, scanline resampling or damage repair. Decode accepts ideal, forward-facing modules only. Maximum text is 256 bytes; allocate 4096 modules and 257 decoded bytes. Retail check digit follows GS1 modulo-10 weighting.

Run `cc -std=c11 -Ikernels tests/test-ident-barcode.c -o /tmp/bc && /tmp/bc` from millstone.
