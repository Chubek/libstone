# P8CC standard library

The base library is ordinary Pascal-P8 source. Its routines run in the P8Code
interpreter and in the scalar AMD64 backend, with no host services required.

## Use the base library

Place a `// p8cc:stdlib base` marker on its own line after the `program` header
and before application declarations. Expand into a new source file before
passing it to the compiler. From the P8CC directory:

```sh
python3 stdlib/expand.py stdlib/examples/base.p8pas > base-example.p8pas
bin/p8cc interpret base-example.p8pas  # prints 42
bin/p8cc compile -O base-example.p8pas -o base-example.p8
bin/p8cc interpret base-example.p8
```

The markers are a comment convention for `expand.py`. The helper writes to
standard output and expands only the named, bundled fragments. You can use
both `base` and `os` in one program, with one marker per line. Put markers
outside block comments. Diagnostics refer to the expanded file. For embedding
or manual composition, insert the corresponding `.p8inc` declarations at
the same declaration boundary and pass the resulting complete source to the
SDK.

## Integer API

`integer` is signed 32-bit. `p8_integer_min` and `p8_integer_max` are its two
endpoints.

| Declaration | Result |
| --- | --- |
| `p8_min(a, b: integer): integer` | Smaller input. |
| `p8_max(a, b: integer): integer` | Larger input. |
| `p8_abs(value: integer): integer` | Absolute value. `p8_integer_min` traps on checked overflow. |
| `p8_clamp(value, lower, upper: integer): integer` | Value constrained to the inclusive interval. An inverted interval traps via `assert`. |
| `p8_floor_div(value, divisor: integer): integer` | Quotient rounded toward negative infinity. A nonpositive divisor traps via `assert`. |
| `p8_floor_mod(value, divisor: integer): integer` | Remainder in `[0, divisor)`, even for a negative value. A nonpositive divisor traps via `assert`. |

For example, `p8_floor_div(-7, 3) = -3` and `p8_floor_mod(-7, 3) = 2`.

## ASCII byte API

These routines take `byte` (unsigned 8-bit). They use fixed ASCII values;
bytes above 127 are left unchanged by case conversion and are never classified
as letters, digits or whitespace.

| Declaration | Result |
| --- | --- |
| `p8_ascii_isdigit(value: byte): boolean` | `true` for `0` through `9`. |
| `p8_ascii_isalpha(value: byte): boolean` | `true` for `A` through `Z` or `a` through `z`. |
| `p8_ascii_isspace(value: byte): boolean` | `true` for space, tab, LF, VT, FF or CR. |
| `p8_ascii_tolower(value: byte): byte` | Converts an ASCII uppercase letter to lowercase, otherwise returns the input. |
| `p8_ascii_toupper(value: byte): byte` | Converts an ASCII lowercase letter to uppercase, otherwise returns the input. |
| `p8_ascii_digit_value(value: byte): integer` | Decimal digit value (`0` through `9`), or `-1` for any other byte. |

## Hosted OS API

The optional `// p8cc:stdlib os` fragment uses the interpreter's fixed host
intrinsics. Enable them explicitly when running from the CLI. Embedders grant
the individual operations the program needs through the P8Code interpreter's
host services. Calls to ungranted operations trap. The scalar AMD64 backend
does not support this fragment.

```sh
python3 stdlib/expand.py stdlib/examples/os.p8pas > byte-code.p8pas
printf A | bin/p8cc interpret --host-intrinsics byte-code.p8pas  # prints 65
```

| Declaration | Result |
| --- | --- |
| `p8_read_byte(): integer` | Byte from standard input as `0` through `255`, `p8_eof` (`-1`) at end of input, or `p8_io_error` (`-2`) on error. |
| `p8_write_byte(value: byte): boolean` | Writes one byte to standard output. |
| `p8_error_byte(value: byte): boolean` | Writes one byte to standard error. |
| `p8_flush_output(): boolean` | Flushes standard output. |
| `p8_flush_error(): boolean` | Flushes standard error. |
| `p8_write_integer(value: integer): boolean` | Writes an ASCII signed decimal integer to standard output. |
| `p8_write_qword(value: qword): boolean` | Writes an ASCII unsigned 64-bit decimal integer to standard output. |
| `p8_write_newline(): boolean` | Writes ASCII LF to standard output. |
| `p8_monotonic_ns(): qword` | Monotonic nanoseconds relative to the host clock adapter's origin. Use differences to measure elapsed time. |
| `p8_unix_seconds(): longint` | Wall-clock time as signed Unix seconds. |

The write and flush functions return `true` on success and `false` on
stream error. An integer write can leave a partial result. The numeric
functions do not add a newline or flush; call those operations explicitly
when needed. Reads and writes may block on the configured streams.

For example, to run an already compiled `module` whose only host operation
is writing to standard output:

```cpp
p8code::HostServices host;
using Intrinsic = p8code::HostIntrinsic;
host.intrinsics.emplace(Intrinsic::stdout_write_byte,
    p8code::make_host_intrinsic(Intrinsic::stdout_write_byte, stdout));
p8code::Interpreter(module, {}, &host).run();
```
