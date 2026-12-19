# Lua delivery filters

These sinks consume the selected format's serialized bytes in `lshiba30.data`.
They pass bytes to Shiba30 through `lshiba30.write(bytes)`. The CLI sends the
result to its output stream or, with `-o`, to an atomically replaced file. SDK
clients can read the result through `sh_output` when no path is specified.

| Script | Output contract |
| --- | --- |
| `frame.lua` | The byte length in unsigned ASCII decimal with no leading zeroes, one LF (`0a`), then exactly that many unmodified payload bytes. There is no trailing delimiter. Read through the first LF, then read the specified number of bytes. |
| `hex.lua` | Two lowercase ASCII hexadecimal digits per payload byte, followed by one LF. There are no spaces, prefixes, or line wraps. |

Neither filter uses the destination hint. Embedded NULs, newlines and non-UTF-8
bytes are supported. In the following regression examples, all columns show
the exact bytes in hexadecimal:

| Input bytes | `frame.lua` output | `hex.lua` output |
| --- | --- | --- |
| Empty | `30 0a` | `0a` |
| `41 00 0a ff` | `34 0a 41 00 0a ff` | `34 31 30 30 30 61 66 66 0a` |

## CLI regression example

From `cornerstone/Shiba30`, with `shiba` on your `PATH`, compare both
transports with the same unfiltered BSON:

```sh
shiba --format bson examples/blocks.c > plain.bson
shiba --format bson --lua sink frame sinks/frame.lua --sink frame examples/blocks.c > framed.bson
shiba --format bson --lua sink hex sinks/hex.lua --sink hex -o bson.hex examples/blocks.c
python3 - <<'PY'
from pathlib import Path

plain = Path("plain.bson").read_bytes()
assert b"\0" in plain
assert Path("framed.bson").read_bytes() == str(len(plain)).encode("ascii") + b"\n" + plain
assert Path("bson.hex").read_bytes() == plain.hex().encode("ascii") + b"\n"
PY
```
