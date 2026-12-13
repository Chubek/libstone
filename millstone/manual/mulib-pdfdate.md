# mulib-pdfdate

Parse and format PDF date **contents**, independently of PDF object parsing.
Include `mulib-pdfdate.h`; define `MULIB_IMPL_PDFDATE` and
`MULIB_IMPL_TYPECORE` in exactly one translation unit each.

## API

`mulib_pdfdate_parse(const char *text, size_t length, mulib_pdfdate_t *out)`
reads exactly `length` bytes, without requiring a terminating NUL.
`mulib_pdfdate_format(const mulib_pdfdate_t *date, mulib_typecore_buf_t *out)`
appends ASCII bytes without a terminating NUL. Both return 1 on success, 0 on
failure; the destination struct or buffer is unchanged on failure. Buffers
must be valid typecore buffers. The caller owns and frees them with
`mulib_typecore_free`.

The struct contains unsigned `year`, `month`, `day`, `hour`, `minute`,
`second`, `precision`, `zone_hour`, `zone_minute`, and a `zone` enum.
Precision 1 through 6 means the last present field is respectively year,
month, day, hour, minute, or second. Missing month and day default to 1;
missing time fields default to 0. When constructing a struct manually, these
defaults are required for omitted fields. Zones are
`MULIB_PDFDATE_ZONE_UNSPECIFIED`, `MULIB_PDFDATE_ZONE_UTC`,
`MULIB_PDFDATE_ZONE_PLUS`, and `MULIB_PDFDATE_ZONE_MINUS`. Zone components
must be zero for unspecified or UTC. Offsets represent local time relative to
UTC, and their sign is preserved even for zero.

## Grammar and limits

Accepts an optional `D:` followed by four digits of year and zero to five
consecutive two-digit components (`MMDDHHmmSS`). A zone can follow any
precision: `Z`, `+HH`, `-HH`, or signed hours followed by `'mm` and an
optional closing apostrophe. No whitespace, trailing bytes, embedded NUL,
timezone names, or alternative separators are accepted. Formatting always
emits `D:`, retains precision and zone presence/sign, and renders signed
offsets as `+HH'mm'` or `-HH'mm'`; it does not preserve the original spelling.

Years 0001–9999 use the proleptic Gregorian calendar, including leap-year
validation. Months are 1–12, days must exist, hours are 0–23, and minutes and
seconds are 0–59. Leap seconds are rejected. Offset hours are 0–23 and
minutes 0–59; no geographic timezone or real-world offset policy is applied.
This intentionally bounded subset is not a permissive parser for every
nonconforming PDF producer. It does not decode PDF literal/hex strings,
convert to UTC, access the system clock, or interpret timezones and DST.

From `millstone/`:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdfdate.c -o /tmp/test-pdfdate
/tmp/test-pdfdate
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdfdate.c -o /tmp/example-pdfdate
/tmp/example-pdfdate
```
