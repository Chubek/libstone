# Flate filters

The `filter` operator supports `/FlateDecode` and `/FlateEncode` over guest
strings and appropriately readable or writable guest files (PLRM §3.13,
Tables 3.19–3.20, and the `filter` entry in §8.2). For example:

```postscript
/buffer 128 string def
/encoded buffer << /Effort 6 >> /FlateEncode filter def
encoded (hello) writestring
encoded closefile
buffer /FlateDecode filter 8 string readstring  % (hello) false
```

The filter reads or writes a single RFC 1950 zlib member. A decode filter
leaves trailing bytes on its source file for the next reader. `flushfile`
on a decode filter discards through EOD. On an encode filter it sends the
available data with a zlib sync flush without finishing the member; an
incomplete adaptive PNG row may still be buffered. Ghostscript can defer
more compressed output until close. `closefile` finishes encoding.
`CloseSource` and `CloseTarget` default to `false`.

Both filters support `Predictor` values `1`, `2`, and `10`–`15`, using the
PLRM's `Columns`, `Colors`, and `BitsPerComponent` parameters (1, 2, 4, or 8
bits). A PNG decoder uses the tag in each row. Encoder predictor `15`
chooses the row's predictor by the minimum sum of absolute signed differences;
the chosen tag and compressed bytes can differ from other implementations.
`Effort` (`-1` to `9`) applies only to encoding; `-1` uses zlib's default.

The interpreter requires zlib development files when building and consumes
its codec in-process. The guest supplies bytes and parameters and has no
access to host paths through either filter. The shared filter limits cap
uncompressed input/output at 65,535 bytes per filter, and a session can
have up to 32 live zlib codecs. File-backed decoding reads compressed input
one byte at a time to preserve the shared source cursor; large filter chains
can reach the ordinary per-submission instruction limit first. If a target
write fails after the codec has advanced, retries return the same error.

Truncated members and failed zlib checksums report `ioerror` when read
through EOD; Ghostscript also accepts some unchecked or truncated input.
Procedure endpoints, raw deflate, gzip streams, zlib preset dictionaries,
and Ghostscript extensions such as 16-bit predictors are outside this support.
`tests/filter-driver.py` accepts `--ghostscript` to cross-decode supported
cases with an installed `gs`; the regular tests use Python zlib fixtures.
