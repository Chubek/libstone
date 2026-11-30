# CCAMR value and numeric model

Status: **implemented and tested** for the value half of completion phase 3
(`include/ccamr/value.hpp`, `include/ccamr/number.hpp`, `tests/value_test.cpp`).
`Value` remains object-agnostic: it stores an opaque `Object*` for tables,
functions, userdata and threads. The object model, GC, metatables and
metamethods live in `object.hpp`, `gc.hpp`, `table.hpp` and `metamethod.hpp`
and are documented in `docs/gc.md` and `docs/tables.md`. Do not claim Lua 5.4
conformance beyond what the tests below demonstrate.

## Value representation

`ccamr::Value` is a `std::variant` with exactly these alternatives, in this
order (the order is part of the observable storage contract):

```
std::monostate  -> nil
bool            -> boolean
std::int64_t    -> number, integer subtype  (lua_Integer = 64-bit)
double          -> number, float subtype    (lua_Number = IEEE-754 binary64)
std::string     -> string                   (byte string, may hold '\0')
Object*         -> heap object placeholder  (table/function/userdata/thread)
```

`Value::type()` returns the Lua `type` name; integer and float both report
`"number"`. `Value::number_type()` (also `ccamr::math_type`) returns
`"integer"`, `"float"` or `nullptr`, matching `math.type`. `Value::truthy()`
is false only for nil and `false`. Objects are compared and identified by
pointer and are never allocated or freed by these headers.

`Object` is forward-declared here and defined by `object.hpp`. The single
`object_type_name(const Object*)` hook reads the object prefix written by that
model; a foreign `Object*` with no recognizable prefix still reports
`"table"` rather than guessing or crashing.

Constructors: `Value()` (nil), `Value(std::nullptr_t)`, `Value(bool)`,
`Value(std::int64_t)`, any other integral type (mapped to `lua_Integer`),
`Value(double)`, `Value(std::string)`, `Value(std::string_view)`,
`Value(const char*)`, `Value(Object*)`. `Value(0)` is therefore unambiguous.
There is no `Value(unsigned 64-bit)` range check: Lua has one integer type, so
values above `INT64_MAX` are out of contract.

## Numeric semantics (exact)

* **Integer subtype**: `std::int64_t`, two's complement, wrapping on overflow.
  `+`, `-`, `*`, unary `-` wrap (`wrap_add/sub/mul/neg`); `INT64_MIN` negation
  is `INT64_MIN`; `INT64_MAX + 1 == INT64_MIN`. No undefined behaviour: all
  wrapping goes through unsigned arithmetic.
* **Float subtype**: binary64. `/` is always float division, `^` is always
  float exponentiation (`std::pow`), including for integer operands
  (`2^2 == 4.0`, `math.type(2^2) == "float"`).
* **Mixed arithmetic**: if both operands are integers after coercion the
  integer operation is used; otherwise both are converted to `double` (an
  integer may round: `2^53 + 1` becomes `2^53`).
* **String coercion** applies to `+ - * / // % ^` and unary minus, through the
  same numeral grammar as literals, and it preserves the subtype it produced:
  `"10"+1 == 11` (integer), `"1e1"*1 == 10.0` (float), `-"2.5" == -2.5`.
  Failures raise `ccamr::Error`; nothing is silently ignored.
* **Bitwise operations** (`& | ~ << >>` and unary `~`) take numbers only.
  A float must hold an exact integer value in `[-2^63, 2^63)`, otherwise the
  error is `number has no integer representation`. Non-numbers (including
  strings, matching Lua 5.4) raise a bitwise-operation type error.
* **Shifts** are logical (unsigned) on 64 bits: `-1 >> 1 == INT64_MAX`.
  Shift counts `>= 64` or `<= -64` produce `0`; a negative count shifts in the
  opposite direction (`1 << -1 == 0`, `1 >> -1 == 2`).
* **Floor division `//`** rounds towards negative infinity; **modulo `%`** has
  the divisor's sign (`-7 // 2 == -4`, `-7 % 2 == 1`, `7 % -2 == -1`).
  Integer `// 0` and `% 0` raise `attempt to divide by zero` /
  `attempt to perform 'n%0'`. `INT64_MIN // -1 == INT64_MIN` and
  `INT64_MIN % -1 == 0` (they wrap, they do not trap).
  Float `//` is `floor(x/y)` (so `1 // 0.0 == inf`) and float `%` is `fmod`
  with Lua's sign fixup (so `1 % 0.0` is NaN, never an error).
* **Comparison and equality never round.** Integer vs float ordering uses an
  exact comparison (`compare_int_float`), so `9007199254740993 <
  9007199254740992.0` is false and `9007199254740993 == 9007199254740992.0`
  is false even though the integer converts to that double. Integer/float
  equality requires an exactly representable value (`3 == 3.0`, `-0.0 == 0`).
  NaN is unordered and never equal to anything, including itself.
  `-0.0` keeps its sign bit; integer `0` and float `-0.0` compare equal.
* **Ordering helpers**: `ccamr::compare_numbers(a, b)` returns `-1/0/1`, or `2`
  when a NaN is involved. `value_less`/`value_less_equal` accept two numbers or
  two strings and otherwise throw `attempt to compare X with Y`.
* **Equality helpers**: `raw_equal(a, b)` is Lua's raw equality (no
  metamethods, objects by identity, strings by bytes, booleans, nil).

## Conversions

```cpp
Number ccamr::value_tonumber(const Value&) noexcept;  // numbers + string coercion
Number ccamr::value_number(const Value&) noexcept;    // numbers only
bool   ccamr::tonumber(const Value&, double&) noexcept;
bool   ccamr::tointeger(const Value&, std::int64_t&) noexcept;  // exact only
bool   ccamr::float_to_integer(double, std::int64_t&) noexcept; // F2Ieq
bool   ccamr::raw_equal(const Value&, const Value&) noexcept;
bool   ccamr::is_nil(const Value&) noexcept;
bool   ccamr::value_tostring(const Value&, std::string&);  // false for objects
Value  ccamr::value_concat(const Value&, const Value&, Span = {});
```

`Number` is `{ kind, integer, real }` with `NumKind::none|integer|floating`
(`floating` is spelled that way because `float` is a C++ keyword).

## `number.hpp`: parsing and formatting

```cpp
Number     str2num(std::string_view) noexcept;            // full Lua grammar
bool       str2int(std::string_view, std::int64_t&) noexcept;
bool       str2float(std::string_view, double&) noexcept;
bool       str2int_base(std::string_view, int base,
                        std::int64_t&) noexcept;          // tonumber(s, base)
bool       float_to_integer(double, std::int64_t&) noexcept;
std::string num2str(std::int64_t);   std::string num2str(double);
std::string num2str_hex(double);     // C "%a" compatible, for string.format("%a")
```

Grammar accepted by `str2num` (leading/trailing ASCII spaces allowed):

| form | result |
| --- | --- |
| `[+-]digits` that fit `lua_Integer` | integer |
| `[+-]digits` that overflow `lua_Integer` | float (rounded) |
| `[+-]0x hexdigits` | integer, wrapped modulo 2^64 |
| `[+-]digits[.digits][eE[+-]digits]` | float |
| `[+-]0x hexdigits[.hexdigits][pP[+-]digits]` | float |
| anything else (`1e`, `0x`, `inf`, `nan`, `1 2`, `--1`) | nil (`is_none()`) |

Decimal floats are converted with `std::from_chars` (`chars_format::general`),
which is locale-independent and correctly rounded. Hexadecimal floats use
Lua's own accumulation algorithm (30 significant digits, `ldexp`), so they
round exactly like `lobject.c:lua_strx2number`. Out-of-range decimal exponents
give `inf`/`-inf` (huge) or `0.0` (tiny) like `strtod`, never UB.

Integer parsing follows `lobject.c:l_str2int`: decimal magnitudes are limited
to the `lua_Integer` range (with `INT64_MIN` allowed for a negative numeral),
while hexadecimal numerals wrap, so `0xFFFFFFFFFFFFFFFF == -1` and
`0x10000000000000000 == 0`.

`num2str(double)` reproduces `lua_number2str` (`"%.14g"`) plus Lua's `".0"`
rule, using `std::to_chars` so no printf or locale is involved:
`1/3 -> "0.33333333333333"`, `2.0 -> "2.0"`, `1e15 -> "1e+15"`,
`1e-5 -> "1e-05"`, `-0.0 -> "-0.0"`, `inf`/`-inf`, NaN as `nan`/`-nan`
(platform sign, as in C). `num2str(std::int64_t)` writes exact decimal digits
without printf and handles `INT64_MIN`. `num2str_hex` emits `%a`-style text
(`0x1.ap+2`); `inf`/`nan` are printed without a `0x` prefix.

Verified against `lua5.4` (5.4.9) on this machine: 3000 random bit patterns round-trip
through `num2str_hex`/`str2num` and `num2str` matched `tostring` for every one
of them, including subnormals.

## Known divergences from Lua 5.4

1. **String comparison** (`value_less`) is byte-wise. Lua 5.4 compares string
   chunks with `strcoll`, so ordering of non-ASCII text follows the host
   locale. CCAMR is deliberately locale-free and deterministic.
2. **Locale decimal point.** Lua accepts the C locale's decimal separator in
   hex numerals and prints it in numbers; CCAMR always uses `'.'`. Under the
   default `"C"`/`"POSIX"` locale (Lua's own default) behaviour is identical.
3. **Error message wording** is close to, but not byte-identical with, Lua's.
   Recent Lua 5.4 releases report `attempt to add a 'number' with a 'string'`;
   CCAMR reports
   `attempt to perform arithmetic on a string value`. Error **conditions**
   match; message text is not frozen.
4. **`Object*` type naming** uses the prefix written by `object.hpp`; a foreign
   pointer with no recognizable prefix reports `"table"`.
5. **No metamethods in this header.** `raw_equal`, arithmetic and comparison
   here are the raw operations; `metamethod.hpp` applies `__eq`, `__add`,
   `__lt`, `__tostring`, `__concat` fallbacks where Lua requires them.
6. **No multi-results, no `Value` GC roots in this header.** Single values
   only; the VM and GC own result lists and root registration.
7. **NaN text sign** and the sign of `0.0/0.0` are platform-dependent in Lua
   too; tests only assert that NaN spells `nan`/`-nan`.
8. `uint64_t` values above `INT64_MAX` passed to `Value` are out of contract
   (Lua has no unsigned integer type).

## Tests

```sh
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    tests/value_test.cpp -o /tmp/value_test && /tmp/value_test
# value tests passed
```

Covered exact cases include `INT64_MIN` negation and abs, `INT64_MAX + 1`,
`2^63` as a float, `9007199254740993` vs `2^53`, `-0.0`, integer/float key
equality, the full `//`/`%` sign matrix, shift edge cases (`1<<63`, `1<<64`,
`1>>-1`, `-1>>1`), coercion successes and failures, malformed numeral
rejection, base-2..36 conversion and hex-float round trips.
