# Stable EDIR C ABI and command-line SDK

The C API is declared in `<edir/edir.h>` (C11 or C++). Library consumers
use the EDIR CMake target; the C declarations do not expose C++ classes,
STL types, exceptions, JSON-library types or implementation storage. ABI
version 1 is returned by `edir_abi_version()`. Status codes are fixed
numeric values and can be formatted with `edir_status_string()`.

## Lifetimes and error contracts

* `edir_profile_load` parses a complete in-memory JSON or EDIR binary
  profile, validates it and publishes an immutable profile handle on success.
  AUTO detects the EDIR binary magic and otherwise attempts JSON. Loading
  neither executes profile text nor implicitly loads external providers.
* `edir_profile_derive` applies a versioned JSON profile overlay and returns
  a separate validated immutable profile without modifying its base.
* `edir_codec_create` copies that profile and resolves the requested
  mode and feature closure. Its lifetime is independent of the original
  profile. Pass a null mode to select the profile's default (if defined)
  and choose whether default features are included.
* `edir_decode` returns an owned decoded-instruction handle; it records
  the exact consumed encoding, any bounded disambiguating lookahead and
  normalized logical operands. It **does
  not** consume a caller-owned input stream: use its `consumed` to advance.
* `edir_encode`, `edir_encode_mnemonic`, `edir_encode_symbolic`, and
  `edir_encode_exact` publish owned encoding handles. The former chooses a
  form explicitly by its stable ID; mnemonic selection follows canonical
  ranking. Exact encoding revalidates the original decoded claims against
  the target codec. Symbolic bindings produce explicit fixup records, not
  applied relocations.
* Every owning handle has a matching `*_free` function, accepting null.
  Create/encode/decode functions leave output handles unchanged on failure.
  Returned strings and prefix arrays are borrowed until the owning handle
  is destroyed. Fixed-width numeric values and C structures are copied.
  Immutable handles may be queried concurrently; callers synchronize release.
* Optional `edir_error` receives the status and NUL-terminated diagnostic
  text. The 512-byte inline buffer may truncate long messages. Exception
  propagation is caught at ABI boundaries. Invalid input pointers are not
  recoverable memory faults: pointer/length arguments must describe valid,
  accessible storage, C strings must be NUL-terminated, and caller output
  locations must not overlap the handle storage or each other.
* Buffer-copy functions take capacity, a mandatory `required` pointer and
  optional error. A `NULL,0` query reports exact required bytes with
  `EDIR_LIMIT` for nonempty output. Insufficient capacity leaves buffer
  contents unchanged. A successful copy writes exactly `required` bytes;
  no trailing NUL is appended. `edir_decode` additionally reports a lower
  bound through its optional `required` argument only for `EDIR_NEED_MORE`.
* Enumeration functions distinguish invalid arguments from an out-of-range
  index (`EDIR_NOT_FOUND`). All forms, including external and metadata-only
  records, can be inspected. Executable status is established by the actual
  codec and resolved context, not merely a mnemonic match.

The following fragment assumes `profile_bytes` contains a known profile
and `profile_size` is its length (a profile with a one-byte `a` form and
one 4-bit immediate would encode operand 7 as `a7`):

```c
#include <edir/edir.h>
#include <stdio.h>
#include <stdlib.h>

int example(const void *profile_bytes, size_t profile_size) {
    edir_profile *profile = NULL;
    edir_codec *codec = NULL;
    edir_encoding *encoding = NULL;
    edir_error error;
    uint64_t operands[] = {7};
    unsigned char *output = NULL;
    size_t size = 0;
    int success = 0;

    if (edir_profile_load(profile_bytes, profile_size, EDIR_FORMAT_AUTO,
                          &profile, &error) != EDIR_OK)
        goto done;
    if (edir_codec_create(profile, NULL, NULL, 0, 1, &codec, &error) != EDIR_OK)
        goto done;
    if (edir_encode(codec, "a", operands, 1, &encoding, &error) != EDIR_OK)
        goto done;
    if (edir_encoding_bytes(encoding, NULL, 0, &size, &error) != EDIR_LIMIT)
        goto done;
    output = malloc(size);
    if (!output) goto done;
    if (edir_encoding_bytes(encoding, output, size, &size, &error) != EDIR_OK)
        goto done;
    printf("%02x\n", output[0]);
    success = 1;

done:
    if (!success) fprintf(stderr, "EDIR failed\n");
    free(output);
    edir_encoding_free(encoding);
    edir_codec_free(codec);
    edir_profile_free(profile);
    return success ? 0 : 1;
}
```

All logical values are unsigned 64-bit bit patterns. A signed operand
uses the sign-extended two's-complement representation, e.g.
`(uint64_t)(int64_t)-2`. Scaling and domain checks are performed by the same
validated codec used by C++ consumers. The ABI has no native code
execution, object-file writes or architecture-guessing behavior.

## CLI

```text
edir check profile.json
edir dump profile.edir --pretty
edir convert profile.json profile.edir --to binary
edir convert profile.edir - --to json
edir derive profile.edir overlay.json derived.edir --to binary
edir encode profile.json FORM 7 -2 0x80
edir encode profile.json MNEMONIC 7 --mnemonic
edir encode profile.json FORM @target:-4 --symbolic
edir decode profile.json a7
edir stream profile.json 'a7 b08001'
edir stream profile.json instructions.bin --file
edir reencode profile.json a7
```

A profile or raw-input path of `-` reads stdin; convert output `-` writes
stdout. Binary transport is preserved without Windows text translation.
Hex input accepts whitespace, underscores and colons **between bytes**.
Context flags are `--mode NAME`, repeated `--feature NAME`, and
`--no-default-features`. A `--` separator ends option parsing if an operand
name would otherwise look like an option.

Encode and reencode print compact lowercase hexadecimal. Decode prints one
JSON object describing the first instruction and its consumed length; stream
prints such objects as newline-delimited JSON while advancing input.
Reencode requires exactly one decoded instruction plus, if needed, its
bounded disambiguating lookahead (rejects unrelated trailing input) and
checks exact re-encoding. Decode output keeps `original` and `lookahead`
separate. Only the original instruction bytes are emitted on re-encoding. An explicit stream error terminates decoding
instead of guesses or skipping unknown bytes. Decode/stream operands and
64-bit fixup addends/scales are emitted as **decimal strings**, preserving
values for consumers with a 53-bit JSON number precision limit. For
symbolic encoding, JSON contains output bytes and every fixup bit slice,
scale, signedness and PC adjustment; fixups remain unapplied.

Exit status:

| Status | Meaning |
|---:|---|
| 0 | success |
| 2 | command-line syntax or integer/hex parse error |
| 3 | bad profile, context, serialization or I/O error |
| 4 | need more bytes |
| 5 | invalid instruction/input |
| 6 | unsupported or inactive form |
| 7 | ambiguous |
| 8 | reserved encoding |
| 9 | limit |
| 10 | bad operands |
| 11 | requested form/mnemonic not found |

Output file conversion validates and generates the complete serialized
profile before opening its destination. An operating-system failure during
the write is not transactional. CLI stream input is bounded to 64 MiB.
Serialization and codec limits remain enforced independently.

## Tests

`tests/c_api.c` exercises the C11 ABI against real profiles, exact encoding,
feature implications, symbolic fields, binary integrity and buffer/handle
preservation. `tests/cli.py` invokes the built command-line executable on
temporary JSON/binary profiles, checking encoding, decode, stream,
conversion, derivation, exact re-encoding, priority-prefix lookahead,
inactive features and corrupt input.
