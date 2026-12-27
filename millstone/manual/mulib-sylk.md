# sylk — sparse cells in SYLK exchange text

Define `MULIB_IMPL_SYLK` and dependency `MULIB_IMPL_STRBUF`. This deliberately
restricts SYLK to a content exchange profile: an `ID` record, `C` records with
one-based `Y`/`X` coordinates and one `K` cell per record, and terminal `E`.
Coordinates omitted in a `C` record retain the previous value (initial 1).
Numeric data is delivered as an exact decimal/exponent lexical slice; quoted
strings decode doubled semicolons and quotes. No formula execution, references,
formatting, sheet dimension/metadata records, macros, or spreadsheet application
semantics. The writer emits one malloc-owned `C` record and rejects unsupported
ASCII control/non-ASCII text. Callback data is borrowed transiently; previous
callbacks can have occurred before failure. The input bound is 16 MiB. Test:
`tests/test-data-exchange-text.c`.
